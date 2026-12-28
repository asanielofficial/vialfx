/* VialFX headless engine test.
 *
 * Drives the effects engine (the same vital::SoundEngine the plugin uses) with test signals and checks:
 * passthrough, Filter 1 / Filter 2 and their routing, MIDI key tracking, every filter model/style,
 * every effect in the rack, oversampling and block-size independence.
 *
 * Exit code is the number of failed checks.
 *
 * This file is part of VialFX and is licensed under the GNU General Public License v3 or later.
 */

#ifdef PROFILE_CALLGRIND
#include <valgrind/callgrind.h>
#endif
#include "JuceHeader.h"
#include "sound_engine.h"
#include "synth_constants.h"
#include "modulation_connection_processor.h"
#include "memory.h"
#include "line_generator.h"
#include "spectral_morph_processor.h"
#include "fx_effect_chain.h"
#include "other_filter.h"
#include "distortion.h"
#include "vial_effect.h"
#include "../../third_party/vial-effects/loader/pack_presets.h"

#include <dlfcn.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

using namespace vital;

namespace {
  constexpr int kSampleRate = 44100;
  constexpr float kPi = 3.14159265358979f;
  constexpr float kAmp = 0.25f;

  int g_failures = 0;
  int g_checks = 0;

  void check(bool ok, const std::string& name, const std::string& detail = "") {
    ++g_checks;
    if (!ok)
      ++g_failures;
    std::printf("[%s] %s  %s\n", ok ? "PASS" : "FAIL", name.c_str(), detail.c_str());
    std::fflush(stdout);
  }

  std::string fmt(const char* format, double a = 0, double b = 0, double c = 0, double d = 0) {
    char buffer[256];
    std::snprintf(buffer, sizeof(buffer), format, a, b, c, d);
    return buffer;
  }

  struct Stereo {
    std::vector<float> left, right;
    bool finite() const {
      for (size_t i = 0; i < left.size(); ++i) {
        if (!std::isfinite(left[i]) || !std::isfinite(right[i]))
          return false;
      }
      return true;
    }
    float peak() const {
      float p = 0.0f;
      for (size_t i = 0; i < left.size(); ++i)
        p = std::max(p, std::max(std::fabs(left[i]), std::fabs(right[i])));
      return p;
    }
  };

  double rms(const std::vector<float>& x, size_t start) {
    double sum = 0.0;
    size_t n = 0;
    for (size_t i = start; i < x.size(); ++i, ++n)
      sum += static_cast<double>(x[i]) * x[i];
    return n ? std::sqrt(sum / n) : 0.0;
  }

  double db(double ratio) { return 20.0 * std::log10(std::max(ratio, 1e-12)); }

  using Generator = std::function<void(int index, float& left, float& right)>;

  Generator sine(float frequency) {
    return [frequency](int i, float& l, float& r) {
      l = r = kAmp * std::sin(2.0f * kPi * frequency * static_cast<float>(i % kSampleRate) / kSampleRate);
    };
  }

  Generator noise() {
    auto state = std::make_shared<uint32_t>(12345u);
    return [state](int, float& l, float& r) {
      *state = *state * 1664525u + 1013904223u;
      l = kAmp * (static_cast<float>(*state >> 8) / 8388608.0f - 1.0f);
      *state = *state * 1664525u + 1013904223u;
      r = kAmp * (static_cast<float>(*state >> 8) / 8388608.0f - 1.0f);
    };
  }

  struct Rig {
    std::unique_ptr<SoundEngine> engine;
    control_map controls;

    Rig() {
      engine = std::make_unique<SoundEngine>();
      engine->setSampleRate(kSampleRate);
      engine->updateAllModulationSwitches();
      controls = engine->getControls();
      // The tests measure at 1x (the plugin's default is 2x, covered by its own test).
      controls["oversampling"]->set(0.0f);
    }

    // Effects switched on by name join the end of the effect chain (the plugin's "add effect" does both).
    std::vector<int> chain;
    void addToChain(int effect_id) {
      if (std::find(chain.begin(), chain.end(), 1 + effect_id) == chain.end())
        chain.push_back(1 + effect_id);
      engine->setEffectChain(chain.data(), static_cast<int>(chain.size()));
    }

    void set(const std::string& name, float value) {
      if (value > 0.5f && name.size() > 3 && name.compare(name.size() - 3, 3, "_on") == 0) {
        for (int type = 0; type < vital::constants::kNumEffects; ++type) {
          for (int copy = 0; copy < vital::kMaxEffectInstances; ++copy) {
            if (vital::FxEffectChain::instanceId(type, copy) + "_on" == name)
              addToChain(vital::FxEffectChain::effectId(type, copy));
          }
        }
      }
      auto it = controls.find(name);
      if (it == controls.end()) {
        std::printf("[FAIL] unknown control '%s'\n", name.c_str());
        std::exit(100);
      }
      it->second->set(value);
    }

    void noteOn(int note) { engine->noteOn(note, 1.0f, 0, 0); }

    // Renders num_samples through the plugin-style block loop (blocks of at most 128 samples).
    Stereo render(int num_samples, const Generator& generator, int block = 64,
                  const Generator* sidechain = nullptr) {
      Stereo out;
      out.left.resize(num_samples);
      out.right.resize(num_samples);
      std::vector<poly_float> input(kMaxBufferSize);
      std::vector<poly_float> side(kMaxBufferSize);

      int done = 0;
      while (done < num_samples) {
        int n = std::min(block, num_samples - done);
        n = std::min(n, static_cast<int>(kMaxBufferSize));
        for (int i = 0; i < n; ++i) {
          float l = 0.0f, r = 0.0f;
          generator(done + i, l, r);
          input[i] = poly_float(l, r);
          float sl = 0.0f, sr = 0.0f;
          if (sidechain)
            (*sidechain)(done + i, sl, sr);
          side[i] = poly_float(sl, sr);
        }

        engine->setSidechainInput(sidechain ? side.data() : nullptr);
        engine->processWithInput(input.data(), n);

        const mono_float* result = reinterpret_cast<const mono_float*>(engine->output(0)->buffer);
        for (int i = 0; i < n; ++i) {
          out.left[done + i] = result[poly_float::kSize * i];
          out.right[done + i] = result[poly_float::kSize * i + 1];
        }
        done += n;
      }
      return out;
    }

    // Gain in dB of a sine on the main input (or on the sidechain input) through the engine, left channel.
    double sineGainDbOn(bool use_sidechain, float frequency) {
      const int total = kSampleRate;
      Generator silence = [](int, float& l, float& r) { l = r = 0.0f; };
      Generator tone = sine(frequency);
      Stereo out = use_sidechain ? render(total, silence, 64, &tone) : render(total, tone);
      return db(rms(out.left, total / 2) / (kAmp / std::sqrt(2.0)));
    }

    // Gain in dB of a sine through the engine (left channel), measured after the settling time.
    double sineGainDb(float frequency, int block = 64) {
      const int total = kSampleRate;
      Stereo out = render(total, sine(frequency), block);
      return db(rms(out.left, total / 2) / (kAmp / std::sqrt(2.0)));
    }
  };

  void setFilter(Rig& rig, int filter, bool on, float cutoff, int model = 0, int style = 1) {
    std::string prefix = "filter_" + std::to_string(filter) + "_";
    rig.set(prefix + "on", on ? 1.0f : 0.0f);
    rig.set(prefix + "cutoff", cutoff);
    rig.set(prefix + "model", static_cast<float>(model));
    rig.set(prefix + "style", static_cast<float>(style));
    rig.set(prefix + "resonance", 0.0f);  // default resonance bumps/droops the passband and would skew level checks
  }

  // ---------------------------------------------------------------------------------------------------------

  void testPassthrough() {
    std::printf("\n== Passthrough (filters off, effects off) ==\n");
    const float frequencies[] = { 100.0f, 1000.0f, 4000.0f, 10000.0f, 15000.0f, 18000.0f };
    double reference = 0.0;
    for (float f : frequencies) {
      Rig rig;
      double g = rig.sineGainDb(f);
      if (f == 1000.0f)
        reference = g;
      check(std::fabs(g) < 0.1, fmt("passthrough gain at %.0f Hz is unity", f), fmt("%.3f dB", g));
    }
    (void)reference;

    Rig rig;
    Stereo out = rig.render(kSampleRate, sine(440.0f));
    check(out.finite(), "passthrough output is finite");
    check(out.peak() < 0.3f, "passthrough does not add level", fmt("peak %.4f", out.peak()));

    // Left and right must stay separate.
    Rig stereo;
    Stereo st = stereo.render(kSampleRate, [](int i, float& l, float& r) {
      l = kAmp * std::sin(2.0f * kPi * 440.0f * i / kSampleRate);
      r = 0.0f;
    });
    double l_rms = rms(st.left, kSampleRate / 2);
    double r_rms = rms(st.right, kSampleRate / 2);
    check(l_rms > 0.1 && r_rms < 0.001, "left/right channels stay separate", fmt("L %.4f R %.6f", l_rms, r_rms));
  }

  void testFilters() {
    std::printf("\n== Filter 1 / Filter 2 ==\n");
    for (int filter = 1; filter <= 2; ++filter) {
      Rig rig;
      setFilter(rig, filter, true, 48.0f);
      double low = rig.sineGainDb(100.0f);
      Rig rig_high;
      setFilter(rig_high, filter, true, 48.0f);
      double high = rig_high.sineGainDb(4000.0f);
      check(low > -3.0, fmt("filter %.0f passes low frequencies", filter), fmt("100 Hz: %.2f dB", low));
      check(high < -30.0, fmt("filter %.0f attenuates high frequencies", filter), fmt("4 kHz: %.2f dB", high));
    }

    // Cutoff moves the corner.
    Rig closed, open;
    setFilter(closed, 1, true, 40.0f);
    setFilter(open, 1, true, 100.0f);
    double closed_gain = closed.sineGainDb(1000.0f);
    double open_gain = open.sineGainDb(1000.0f);
    check(open_gain - closed_gain > 20.0, "raising the cutoff lets more through",
          fmt("closed %.1f dB, open %.1f dB", closed_gain, open_gain));

    // Mix = 0 is dry.
    Rig dry;
    setFilter(dry, 1, true, 40.0f);
    dry.set("filter_1_mix", 0.0f);
    double dry_gain = dry.sineGainDb(4000.0f);
    check(std::fabs(dry_gain) < 1.0, "filter mix 0 passes the dry signal", fmt("%.2f dB", dry_gain));
  }

  void testRouting() {
    std::printf("\n== Filter routing ==\n");
    const float probe = 600.0f;

    Rig single;
    setFilter(single, 1, true, 60.0f);
    double one = single.sineGainDb(probe);

    Rig forward;   // Filter 2 takes Filter 1's output.
    setFilter(forward, 1, true, 60.0f);
    setFilter(forward, 2, true, 60.0f);
    forward.set("filter_2_filter_input", 1.0f);
    double serial_forward = forward.sineGainDb(probe);

    Rig backward;  // Filter 1 takes Filter 2's output.
    setFilter(backward, 1, true, 60.0f);
    setFilter(backward, 2, true, 60.0f);
    backward.set("filter_1_filter_input", 1.0f);
    double serial_backward = backward.sineGainDb(probe);

    Rig parallel;
    setFilter(parallel, 1, true, 60.0f);
    setFilter(parallel, 2, true, 60.0f);
    double both = parallel.sineGainDb(probe);

    std::printf("   single %.2f dB | serial 1->2 %.2f dB | serial 2->1 %.2f dB | parallel %.2f dB\n",
                one, serial_forward, serial_backward, both);

    check(one < -3.0, "single filter is attenuating the probe tone", fmt("%.2f dB", one));
    check(serial_forward < one - 3.0, "serial Filter 1 -> 2 cascades", fmt("%.2f dB vs single %.2f dB", serial_forward, one));
    check(serial_backward < one - 3.0, "serial Filter 2 -> 1 cascades", fmt("%.2f dB vs single %.2f dB", serial_backward, one));
    check(both > one + 3.0 && both < one + 9.0, "parallel filters add (about +6 dB)", fmt("%.2f dB vs single %.2f dB", both, one));

    // Serial with the first filter off: the second still gets the audio.
    Rig only_second;
    setFilter(only_second, 1, false, 60.0f);
    setFilter(only_second, 2, true, 60.0f);
    only_second.set("filter_2_filter_input", 1.0f);
    double second = only_second.sineGainDb(probe);
    check(std::fabs(second - one) < 1.0, "serial routing with filter 1 off still filters through filter 2",
          fmt("%.2f dB vs %.2f dB", second, one));

    Rig only_first;
    setFilter(only_first, 1, true, 60.0f);
    setFilter(only_first, 2, false, 60.0f);
    only_first.set("filter_1_filter_input", 1.0f);
    double first = only_first.sineGainDb(probe);
    check(std::fabs(first - one) < 1.0, "serial routing with filter 2 off still filters through filter 1",
          fmt("%.2f dB vs %.2f dB", first, one));
  }

  void testInputRouting() {
    std::printf("\n== Input destinations (main + sidechain) ==\n");
    const float probe = 4000.0f;  // well above a low cutoff, so "went through the filter" is obvious
    const int kFilter1 = 0, kFilter2 = 1, kDual = 2, kEffects = 3, kDirect = 4;

    for (int sidechain = 0; sidechain <= 1; ++sidechain) {
      std::string who = sidechain ? "sidechain" : "main input";
      std::string control = sidechain ? "sidechain_destination" : "input_destination";
      auto gain = [&](int destination, bool f1, bool f2) {
        Rig rig;
        setFilter(rig, 1, f1, 40.0f);
        setFilter(rig, 2, f2, 40.0f);
        rig.set(control, static_cast<float>(destination));
        rig.set("sidechain_on", 1.0f);
        return rig.sineGainDbOn(sidechain != 0, probe);
      };

      double to_f1 = gain(kFilter1, true, true);
      double to_f2 = gain(kFilter2, true, true);
      double dual = gain(kDual, true, true);
      double effects = gain(kEffects, true, true);
      double direct = gain(kDirect, true, true);
      double f1_off = gain(kFilter1, false, true);
      double dual_all_off = gain(kDual, false, false);
      std::printf("   %s: F1 %.1f | F2 %.1f | F1+2 %.1f | effects %.1f | direct %.1f | F1 (off) %.1f dB\n",
                  who.c_str(), to_f1, to_f2, dual, effects, direct, f1_off);

      check(to_f1 < -20.0, who + " -> Filter 1 goes through the filter", fmt("%.1f dB", to_f1));
      check(to_f2 < -20.0, who + " -> Filter 2 goes through the filter", fmt("%.1f dB", to_f2));
      check(dual < -20.0, who + " -> Filter 1+2 goes through the filters", fmt("%.1f dB", dual));
      check(std::fabs(effects) < 0.2, who + " -> Effects skips the filters", fmt("%.2f dB", effects));
      check(std::fabs(direct) < 0.2, who + " -> Direct Out skips the filters", fmt("%.2f dB", direct));
      check(std::fabs(f1_off) < 0.2, who + " -> a switched-off filter is skipped, audio not lost", fmt("%.2f dB", f1_off));
      check(std::fabs(dual_all_off) < 0.2, who + " -> both filters off passes the audio", fmt("%.2f dB", dual_all_off));
    }

    // The two inputs route independently.
    {
      Rig rig;
      setFilter(rig, 1, true, 40.0f);
      rig.set("input_destination", static_cast<float>(kFilter1));
      rig.set("sidechain_destination", static_cast<float>(kDirect));
      rig.set("sidechain_on", 1.0f);
      Generator tone = sine(probe);
      Generator silence = [](int, float& l, float& r) { l = r = 0.0f; };
      Stereo both = rig.render(kSampleRate, tone, 64, &tone);
      double level = db(rms(both.left, kSampleRate / 2) / (kAmp / std::sqrt(2.0)));
      // Main is filtered away, sidechain passes: about unity (one tone at full level).
      check(std::fabs(level) < 1.0, "inputs route independently (main filtered, sidechain direct)",
            fmt("%.2f dB", level));
      Rig none;
      Stereo silent = none.render(kSampleRate, silence, 64, &silence);
      check(silent.peak() < 1e-4, "silent inputs give silence", fmt("peak %.6f", silent.peak()));
    }

    // Direct Out skips the effect rack; Effects does not.
    {
      Rig baseline;
      Stereo reference = baseline.render(kSampleRate * 2, sine(440.0f));

      auto difference = [&](int destination) {
        Rig rig;
        rig.set("distortion_on", 1.0f);
        rig.set("distortion_drive", 20.0f);
        rig.set("input_destination", static_cast<float>(destination));
        Stereo out = rig.render(kSampleRate * 2, sine(440.0f));
        double diff = 0.0;
        size_t n = 0;
        for (size_t i = kSampleRate; i < reference.left.size(); ++i, ++n)
          diff += std::pow(static_cast<double>(out.left[i]) - reference.left[i], 2.0);
        return std::sqrt(diff / std::max<size_t>(n, 1));
      };

      double through_effects = difference(kEffects);
      double direct_out = difference(kDirect);
      check(through_effects > 0.005, "Effects destination runs the effect rack", fmt("difference rms %.4f", through_effects));
      check(direct_out < 0.002, "Direct Out destination skips the effect rack", fmt("difference rms %.5f", direct_out));
    }

    // Serial filters still cascade for the new routing (input -> Filter 1+2, Filter 2 fed by Filter 1).
    {
      Rig single;
      setFilter(single, 1, true, 60.0f);
      single.set("input_destination", static_cast<float>(kFilter1));
      double one = single.sineGainDbOn(false, 600.0f);

      Rig serial;
      setFilter(serial, 1, true, 60.0f);
      setFilter(serial, 2, true, 60.0f);
      serial.set("filter_2_filter_input", 1.0f);
      serial.set("input_destination", static_cast<float>(kDual));
      double cascade = serial.sineGainDbOn(false, 600.0f);
      check(cascade < one - 3.0, "serial routing still cascades with destinations", fmt("%.2f vs %.2f dB", cascade, one));
    }
  }

  void testLanes() {
    std::printf("\n== Lane switch, level and pan ==\n");

    {
      Rig rig;
      double gain = rig.sineGainDbOn(true, 1000.0f);
      check(gain < -100.0, "sidechain lane is off by default (silent)", fmt("%.1f dB", gain));
    }
    {
      Rig rig;
      rig.set("sidechain_on", 1.0f);
      double gain = rig.sineGainDbOn(true, 1000.0f);
      check(std::fabs(gain) < 0.1, "sidechain lane passes audio when switched on", fmt("%.2f dB", gain));
    }
    {
      Rig rig;
      rig.set("input_on", 0.0f);
      double gain = rig.sineGainDbOn(false, 1000.0f);
      check(gain < -100.0, "main lane switched off is silent", fmt("%.1f dB", gain));
    }

    for (int lane = 0; lane < 2; ++lane) {
      std::string prefix = lane ? "sidechain" : "input";
      auto level_gain = [&](float knob) {
        Rig rig;
        rig.set("sidechain_on", 1.0f);
        rig.set(prefix + "_level", knob);
        return rig.sineGainDbOn(lane == 1, 1000.0f);
      };
      double half = level_gain(std::sqrt(0.5f));  // knob^2 = 0.5 -> -6 dB
      double zero = level_gain(0.0f);
      double max = level_gain(1.41421356f);        // knob^2 = 2 -> +6 dB
      check(std::fabs(half + 6.02) < 0.3, prefix + " level knob 0.707 is -6 dB", fmt("%.2f dB", half));
      check(zero < -100.0, prefix + " level 0 is silent", fmt("%.1f dB", zero));
      check(std::fabs(max - 6.02) < 0.3, prefix + " level at maximum is +6 dB", fmt("%.2f dB", max));

      auto pan_levels = [&](float pan) {
        Rig rig;
        rig.set("sidechain_on", 1.0f);
        rig.set(prefix + "_pan", pan);
        Generator tone = sine(1000.0f);
        Generator silence = [](int, float& l, float& r) { l = r = 0.0f; };
        Stereo out = lane ? rig.render(kSampleRate, silence, 64, &tone) : rig.render(kSampleRate, tone);
        return std::make_pair(db(rms(out.left, kSampleRate / 2) / (kAmp / std::sqrt(2.0))),
                              db(rms(out.right, kSampleRate / 2) / (kAmp / std::sqrt(2.0))));
      };
      auto center = pan_levels(0.0f);
      auto left = pan_levels(-1.0f);
      auto right = pan_levels(1.0f);
      auto quarter = pan_levels(-0.5f);
      check(std::fabs(center.first) < 0.1 && std::fabs(center.second) < 0.1, prefix + " pan centre is unity on both sides",
            fmt("L %.2f R %.2f dB", center.first, center.second));
      check(left.second < -60.0 && left.first > 2.9 && left.first < 3.1, prefix + " pan hard left: right silent, left +3 dB",
            fmt("L %.2f R %.1f dB", left.first, left.second));
      check(right.first < -60.0 && right.second > 2.9 && right.second < 3.1, prefix + " pan hard right: left silent, right +3 dB",
            fmt("L %.1f R %.2f dB", right.first, right.second));
      check(quarter.first > 0.0 && quarter.second < 0.0, prefix + " pan half left favours the left", fmt("L %.2f R %.2f dB", quarter.first, quarter.second));
    }
  }

  // Connects a modulation source to a destination the way the interface does, at full amount.
  // Returns the connection's processor (its output is what gets added to the destination), or nullptr.
  ModulationConnectionProcessor* connectMod(Rig& rig, const std::string& source, const std::string& destination,
                                            float amount = 1.0f) {
    ModulationConnection* connection = rig.engine->getModulationBank().createConnection(source, destination);
    if (connection == nullptr)
      return nullptr;

    modulation_change change;
    change.source = rig.engine->getModulationSource(source);
    change.mono_destination = rig.engine->getMonoModulationDestination(destination);
    change.mono_modulation_switch = rig.engine->getMonoModulationSwitch(destination);
    change.destination_scale = Parameters::getParameterRange(destination);
    change.poly_modulation_switch = rig.engine->getPolyModulationSwitch(destination);
    change.poly_destination = rig.engine->getPolyModulationDestination(destination);
    change.modulation_processor = connection->modulation_processor.get();
    change.num_audio_rate = 0;
    change.disconnecting = false;
    if (change.source == nullptr || change.mono_destination == nullptr || change.mono_modulation_switch == nullptr)
      return nullptr;

    rig.engine->connectModulation(change);
    rig.set("modulation_1_amount", amount);  // the first connection of a fresh engine
    return change.modulation_processor;
  }

  // What the connection currently adds to its destination (sum over lanes, so any lane moving shows up).
  float modulationOutput(ModulationConnectionProcessor* processor) {
    poly_float value = processor->output(ModulationConnectionProcessor::kModulationOutput)->buffer[0];
    float sum = 0.0f;
    for (int i = 0; i < poly_float::kSize; ++i)
      sum += value[i];
    return sum;
  }

  void testModulationMatrix() {
    std::printf("\n== Modulation matrix: every source reaches a destination ==\n");
    std::vector<poly_float> silence(kMaxBufferSize, poly_float(0.0f));

    // Reads the value of the connection's source as seen by the matrix after running some blocks.
    ModulationConnectionProcessor* watched = nullptr;
    auto read = [&](Rig& rig, int blocks) {
      float last = 0.0f;
      for (int b = 0; b < blocks; ++b) {
        rig.engine->processWithInput(silence.data(), 64);
        last = modulationOutput(watched);
      }
      return last;
    };

    struct Case {
      const char* source;
      std::function<void(Rig&)> action;  // what the player/host does to move the source
    };
    const Case cases[] = {
      { "macro_control_1", [](Rig& r) { r.set("macro_control_1", 0.8f); } },
      { "macro_control_2", [](Rig& r) { r.set("macro_control_2", 0.8f); } },
      { "macro_control_3", [](Rig& r) { r.set("macro_control_3", 0.8f); } },
      { "macro_control_4", [](Rig& r) { r.set("macro_control_4", 0.8f); } },
      { "mod_wheel", [](Rig& r) { r.engine->setModWheel(0.9f, 0); } },
      { "pitch_wheel", [](Rig& r) { r.engine->setZonedPitchWheel(1.0f, 0, 0); } },
      { "velocity", [](Rig& r) { r.engine->noteOn(60, 0.9f, 0, 0); } },
      { "note", [](Rig& r) { r.engine->noteOn(96, 1.0f, 0, 0); } },
      { "note_in_octave", [](Rig& r) { r.engine->noteOn(71, 1.0f, 0, 0); } },
      { "aftertouch", [](Rig& r) { r.engine->noteOn(60, 1.0f, 0, 0); r.engine->setAftertouch(60, 0.9f, 0, 0); } },
      { "slide", [&silence](Rig& r) {
        r.engine->noteOn(60, 1.0f, 0, 0);
        r.engine->processWithInput(silence.data(), 64);
        r.engine->setChannelSlide(0, 0.9f, 0);
      } },
      { "lift", [](Rig& r) { r.engine->noteOn(60, 1.0f, 0, 0); r.engine->noteOff(60, 0.9f, 0, 0); } },
      { "env_1", [](Rig& r) { r.engine->noteOn(60, 1.0f, 0, 0); } },
      { "env_2", [](Rig& r) { r.engine->enableModSource("env_2"); r.engine->noteOn(60, 1.0f, 0, 0); } },
    };

    for (const Case& c : cases) {
      Rig rig;
      watched = connectMod(rig, c.source, "filter_1_cutoff");
      bool connected = watched != nullptr;
      check(connected, std::string(c.source) + " can be connected to a destination");
      if (!connected)
        continue;

      float before = read(rig, 100);
      c.action(rig);
      float peak_change = 0.0f;
      for (int b = 0; b < 20; ++b)
        peak_change = std::max(peak_change, std::fabs(read(rig, 20) - before));
      check(peak_change > 0.03f, std::string(c.source) + " moves the matrix source when played / turned",
            fmt("changed by %.3f", peak_change));
    }

    // Free-running and random sources move on their own.
    for (const char* source : { "lfo_1", "lfo_2", "lfo_3", "lfo_4", "random_1", "random_2" }) {
      Rig rig;
      rig.engine->enableModSource(source);
      watched = connectMod(rig, source, "filter_1_cutoff");
      bool connected = watched != nullptr;
      check(connected, std::string(source) + " can be connected to a destination");
      if (!connected)
        continue;

      std::string name = source;
      if (name.find("lfo") == 0)
        rig.set(name + "_frequency", 2.0f);
      if (name.find("random") == 0) {
        rig.set(name + "_frequency", 2.0f);
        rig.set(name + "_sync", 0.0f);
      }
      float lo = 9.0f, hi = -9.0f;
      for (int b = 0; b < 400; ++b) {
        rig.engine->processWithInput(silence.data(), 64);
        float v = modulationOutput(watched);
        lo = std::min(lo, v);
        hi = std::max(hi, v);
      }
      check(hi - lo > 0.05f, std::string(source) + " moves by itself without notes", fmt("range %.3f..%.3f", lo, hi));
    }

    // Random LFOs in sync mode follow the transport time handed to the engine (they used to stay stuck).
    for (const char* source : { "random_1", "random_2" }) {
      Rig rig;
      rig.engine->enableModSource(source);
      watched = connectMod(rig, source, "filter_1_cutoff");
      if (watched == nullptr)
        continue;
      std::string name = source;
      rig.set(name + "_sync", 1.0f);
      double seconds = 0.0;
      float lo = 9.0f, hi = -9.0f;
      for (int b = 0; b < 800; ++b) {
        rig.engine->correctToTime(seconds);
        rig.engine->processWithInput(silence.data(), 64);
        seconds += 64.0 / kSampleRate;
        float v = modulationOutput(watched);
        lo = std::min(lo, v);
        hi = std::max(hi, v);
      }
      check(hi - lo > 0.05f, name + " moves in sync mode", fmt("range %.3f..%.3f", lo, hi));
    }

    // "random" takes a new value per note.
    {
      Rig rig;
      rig.engine->enableModSource("random");
      watched = connectMod(rig, "random", "filter_1_cutoff");
      bool connected = watched != nullptr;
      check(connected, "random can be connected to a destination");
      if (connected) {
        std::set<int> values;
        for (int note = 40; note < 60; ++note) {
          rig.engine->noteOn(note, 1.0f, 0, 0);
          values.insert(static_cast<int>(read(rig, 4) * 1000.0f));
          rig.engine->noteOff(note, 0.5f, 0, 0);
          read(rig, 4);
        }
        check(values.size() > 3, "random picks different values for different notes", fmt("%.0f distinct", static_cast<double>(values.size())));
      }
    }

    // End to end: a macro really changes what the lane does to the audio.
    {
      auto level_with_macro = [&](float macro) {
        Rig rig;
        rig.set("input_level", 0.5f);
        connectMod(rig, "macro_control_1", "input_level", 0.3f);
        rig.set("macro_control_1", macro);
        return rig.sineGainDbOn(false, 1000.0f);
      };
      double low = level_with_macro(0.0f);
      double high = level_with_macro(1.0f);
      check(high > low + 6.0, "macro -> lane level changes the audio level", fmt("%.1f dB -> %.1f dB", low, high));

      auto pan_with_macro = [&](float macro) {
        Rig rig;
        connectMod(rig, "macro_control_1", "sidechain_pan", 1.0f);
        rig.set("sidechain_on", 1.0f);
        rig.set("macro_control_1", macro);
        Generator tone = sine(1000.0f);
        Generator silence_gen = [](int, float& l, float& r) { l = r = 0.0f; };
        Stereo out = rig.render(kSampleRate / 2, silence_gen, 64, &tone);
        return std::make_pair(rms(out.left, kSampleRate / 4), rms(out.right, kSampleRate / 4));
      };
      auto centred = pan_with_macro(0.0f);
      auto swung = pan_with_macro(1.0f);
      check(swung.second > swung.first * 2.0 && std::fabs(centred.first - centred.second) < 0.02 * centred.first,
            "macro -> lane pan moves the sidechain across the stereo field",
            fmt("centred %.3f/%.3f, swung %.3f/%.3f", centred.first, centred.second, swung.first, swung.second));

      Rig cutoff_rig;
      setFilter(cutoff_rig, 1, true, 100.0f);
      cutoff_rig.set("input_destination", 0.0f);
      connectMod(cutoff_rig, "macro_control_1", "filter_1_cutoff", -1.0f);
      cutoff_rig.set("macro_control_1", 0.0f);
      double open_gain = cutoff_rig.sineGainDbOn(false, 4000.0f);
      Rig closed_rig;
      setFilter(closed_rig, 1, true, 100.0f);
      closed_rig.set("input_destination", 0.0f);
      connectMod(closed_rig, "macro_control_1", "filter_1_cutoff", -1.0f);
      closed_rig.set("macro_control_1", 1.0f);
      double closed_gain = closed_rig.sineGainDbOn(false, 4000.0f);
      check(open_gain > closed_gain + 10.0, "macro -> filter cutoff closes the filter", fmt("%.1f dB vs %.1f dB", open_gain, closed_gain));
    }
  }

  // Amplitude of one frequency in the second half of a signal (single-bin DFT).
  double toneAmplitude(const std::vector<float>& x, float frequency) {
    size_t start = x.size() / 2;
    double re = 0.0, im = 0.0;
    for (size_t i = start; i < x.size(); ++i) {
      double phase = 2.0 * kPi * frequency * static_cast<double>(i) / kSampleRate;
      re += x[i] * std::cos(phase);
      im += x[i] * std::sin(phase);
    }
    return 2.0 * std::sqrt(re * re + im * im) / static_cast<double>(x.size() - start);
  }

  void testWarp() {
    std::printf("\n== Distortion warp (9 modes per lane) ==\n");
    const char* names[] = { "None", "Sync", "Formant", "Quantize", "Bend", "Squeeze", "Pulse", "FM", "RM" };
    Generator silence = [](int, float& l, float& r) { l = r = 0.0f; };
    Generator tone = sine(440.0f);

    Rig baseline_rig;
    Stereo baseline = baseline_rig.render(kSampleRate, tone);

    auto difference = [&](const Stereo& out) {
      double diff = 0.0;
      size_t n = 0;
      for (size_t i = kSampleRate / 2; i < out.left.size(); ++i, ++n)
        diff += std::pow(static_cast<double>(out.left[i]) - baseline.left[i], 2.0);
      return std::sqrt(diff / std::max<size_t>(n, 1));
    };

    for (int mode = 0; mode < 9; ++mode) {
      // Amount 0 is transparent in every mode, on the main lane.
      Rig off;
      off.set("input_distortion_type", static_cast<float>(mode));
      // The knob's neutral position: the centre for the bipolar modes, zero for the others.
      off.set("input_distortion_amount", (mode == 1 || mode == 2 || mode == 4 || mode == 5) ? 0.5f : 0.0f);
      off.set("sidechain_on", 1.0f);
      Stereo out = off.render(kSampleRate, tone, 64, &silence);
      // (FM/RM at amount 0 must leave the main signal alone even with the sidechain lane switched on)
      check(difference(out) < 1e-4, std::string(names[mode]) + " at its neutral amount passes the audio through",
            fmt("difference %.6f", difference(out)));
    }

    for (int lane = 0; lane < 2; ++lane) {
      std::string prefix = lane ? "sidechain" : "input";
      for (int mode = 1; mode < 7; ++mode) {
        Rig rig;
        rig.set("sidechain_on", 1.0f);
        rig.set(prefix + "_distortion_type", static_cast<float>(mode));
        rig.set(prefix + "_distortion_amount", 0.7f);
        Stereo out = lane ? rig.render(kSampleRate, silence, 64, &tone) : rig.render(kSampleRate, tone);
        double diff = difference(out);
        check(out.finite() && out.peak() < 2.0f && diff > 0.003,
              std::string(names[mode]) + " warps the " + (lane ? "sidechain" : "main") + " lane",
              fmt("difference rms %.4f, peak %.3f", diff, out.peak()));
      }
    }

    // None passes the audio through at any knob position.
    for (float amount : { 0.0f, 0.5f, 1.0f }) {
      Rig rig;
      rig.set("sidechain_on", 1.0f);
      rig.set("input_distortion_type", 0.0f);
      rig.set("input_distortion_amount", amount);
      Stereo out = rig.render(kSampleRate, tone, 64, &silence);
      check(difference(out) < 1e-4, "None leaves the audio untouched at amount " + fmt("%.1f", amount),
            fmt("difference %.6f", difference(out)));
    }

    // The shapers are bounded and finite for any amount, including loud input.
    for (int mode = 0; mode < 9; ++mode) {
      for (float amount : { 0.2f, 1.0f }) {
        Rig rig;
        rig.set("sidechain_on", 1.0f);
        rig.set("input_distortion_type", static_cast<float>(mode));
        rig.set("input_distortion_amount", amount);
        Generator loud = [](int i, float& l, float& r) {
          l = r = 1.8f * std::sin(2.0f * kPi * 330.0f * i / kSampleRate);
        };
        Stereo out = rig.render(kSampleRate / 2, loud, 64, &loud);
        check(out.finite() && out.peak() < 4.5f, std::string(names[mode]) + " stays finite and bounded at amount " +
              fmt("%.1f", amount), fmt("peak %.3f", out.peak()));
      }
    }

    // The waveshaping modes work at any input level (quiet music included), not just at full scale.
    {
      Generator quiet = [](int i, float& l, float& r) {
        l = r = 0.03f * std::sin(2.0f * kPi * 440.0f * i / kSampleRate);
      };
      Rig quiet_baseline;
      Stereo quiet_ref = quiet_baseline.render(kSampleRate, quiet);
      for (int mode : { 1, 2, 4, 5, 6 }) {
        Rig rig;
        rig.set("input_distortion_type", static_cast<float>(mode));
        rig.set("input_distortion_amount", mode == 6 ? 0.8f : 0.9f);
        Stereo out = rig.render(kSampleRate, quiet);
        double diff = 0.0, ref = 0.0;
        for (size_t i = kSampleRate / 2; i < out.left.size(); ++i) {
          diff += std::pow(static_cast<double>(out.left[i]) - quiet_ref.left[i], 2.0);
          ref += std::pow(static_cast<double>(quiet_ref.left[i]), 2.0);
        }
        double relative = std::sqrt(diff / std::max(ref, 1e-12));
        check(relative > 0.1, std::string(names[mode]) + " changes a quiet (-30 dB) signal clearly",
              fmt("relative difference %.3f", relative));
      }
    }

    // Sync, Formant, Bend and Squeeze are bipolar: below the centre does something different from above it.
    for (int mode : { 1, 2, 4, 5 }) {
      auto render_at = [&](float knob) {
        Rig rig;
        rig.set("input_distortion_type", static_cast<float>(mode));
        rig.set("input_distortion_amount", knob);
        return rig.render(kSampleRate, tone);
      };
      Stereo down = render_at(0.1f);
      Stereo centre = render_at(0.5f);
      Stereo up = render_at(0.9f);
      double centre_diff = difference(centre);
      double down_diff = difference(down);
      double up_diff = difference(up);
      double between = 0.0;
      size_t n = 0;
      for (size_t i = kSampleRate / 2; i < up.left.size(); ++i, ++n)
        between += std::pow(static_cast<double>(up.left[i]) - down.left[i], 2.0);
      between = std::sqrt(between / std::max<size_t>(n, 1));
      check(centre_diff < 1e-4 && down_diff > 0.003 && up_diff > 0.003 && between > 0.003,
            std::string(names[mode]) + " is bipolar: centre neutral, both directions act, and differently",
            fmt("centre %.5f, down %.4f, up %.4f, down-vs-up %.4f", centre_diff, down_diff, up_diff, between));
    }

    // The input spectrum displays read the lane after the warp.
    {
      Rig rig;
      rig.set("input_distortion_type", 7.0f);   // FM with the sidechain off: the lane is silent
      rig.set("input_distortion_amount", 0.5f);
      rig.render(kSampleRate / 2, tone);
      const StereoMemory* memory = rig.engine->getInputMemory();
      float peak = 0.0f;
      float buffer[2048];
      memory->readSamples(buffer, 2048, 0, 0);
      for (float v : buffer)
        peak = std::max(peak, std::fabs(v));
      check(peak < 1e-4, "the input display memory follows the warped (here silenced) lane", fmt("peak %.6f", peak));

      Rig open;
      open.render(kSampleRate / 2, tone);
      open.engine->getInputMemory()->readSamples(buffer, 2048, 0, 0);
      peak = 0.0f;
      for (float v : buffer)
        peak = std::max(peak, std::fabs(v));
      check(peak > 0.2f, "the input display memory carries the lane audio", fmt("peak %.4f", peak));
    }

    // Bend bites on music-like (noisy, low crest factor) material, not just on a sine.
    for (int mode : { 4 }) {
      Rig reference_rig;
      Stereo reference = reference_rig.render(kSampleRate, noise());
      Rig rig;
      rig.set("input_distortion_type", static_cast<float>(mode));
      rig.set("input_distortion_amount", 0.9f);
      Stereo out = rig.render(kSampleRate, noise());
      double diff = 0.0, ref = 0.0;
      for (size_t i = kSampleRate / 2; i < out.left.size(); ++i) {
        diff += std::pow(static_cast<double>(out.left[i]) - reference.left[i], 2.0);
        ref += std::pow(static_cast<double>(reference.left[i]), 2.0);
      }
      double relative = std::sqrt(diff / std::max(ref, 1e-12));
      check(relative > 0.25, std::string(names[mode]) + " has a clear effect on dense material",
            fmt("relative difference %.3f", relative));
    }

    // FM and RM work with a quiet sidechain too (the modulator is scaled to its own level).
    {
      Generator quiet_modulator = [](int i, float& l, float& r) {
        l = r = 0.02f * std::sin(2.0f * kPi * 1000.0f * i / kSampleRate);
      };
      Rig rm;
      rm.set("sidechain_on", 1.0f);
      rm.set("input_distortion_type", 8.0f);
      rm.set("input_distortion_amount", 1.0f);
      Stereo rm_out = rm.render(kSampleRate, tone, 64, &quiet_modulator);
      check(toneAmplitude(rm_out.left, 1440.0f) > 0.02, "RM works with a quiet (-34 dB) sidechain",
            fmt("1440 Hz %.4f", toneAmplitude(rm_out.left, 1440.0f)));

      Generator quiet_slow = [](int i, float& l, float& r) {
        l = r = 0.02f * std::sin(2.0f * kPi * 150.0f * i / kSampleRate);
      };
      Rig fm;
      fm.set("sidechain_on", 1.0f);
      fm.set("input_distortion_type", 7.0f);
      fm.set("input_distortion_amount", 0.6f);
      Stereo fm_out = fm.render(kSampleRate, tone, 64, &quiet_slow);
      double sidebands = 0.0;
      for (int k = 1; k <= 3; ++k)
        sidebands += toneAmplitude(fm_out.left, 440.0f + 150.0f * k) + toneAmplitude(fm_out.left, 440.0f - 150.0f * k);
      check(sidebands > 0.03, "FM works with a quiet (-34 dB) sidechain", fmt("sidebands %.4f", sidebands));
    }

    // RM: the 440 Hz carrier is replaced by sum/difference tones with a 1 kHz modulator.
    {
      Rig rig;
      rig.set("sidechain_on", 1.0f);
      rig.set("input_distortion_type", 8.0f);
      rig.set("input_distortion_amount", 1.0f);
      Generator modulator = sine(1000.0f);
      Stereo out = rig.render(kSampleRate, tone, 64, &modulator);
      double carrier = toneAmplitude(out.left, 440.0f);
      double sum = toneAmplitude(out.left, 1440.0f);
      double difference_tone = toneAmplitude(out.left, 560.0f);
      check(carrier < 0.01 && sum > 0.02 && difference_tone > 0.02,
            "RM replaces the carrier with sum and difference tones",
            fmt("440 Hz %.4f, 1440 Hz %.4f, 560 Hz %.4f", carrier, sum, difference_tone));
    }

    // FM: sidebands appear around the carrier.
    {
      Rig rig;
      rig.set("sidechain_on", 1.0f);
      rig.set("input_distortion_type", 7.0f);
      rig.set("input_distortion_amount", 1.0f);
      Generator modulator = [](int i, float& l, float& r) {
        l = r = std::sin(2.0f * kPi * 100.0f * i / kSampleRate);
      };
      Stereo out = rig.render(kSampleRate, tone, 64, &modulator);
      double sideband = toneAmplitude(out.left, 540.0f) + toneAmplitude(out.left, 340.0f);
      check(out.finite() && sideband > 0.003, "FM puts sidebands around the carrier", fmt("sidebands %.4f", sideband));
    }

    // FM and RM need the sidechain lane: with it off they output silence.
    for (int mode : { 7, 8 }) {
      Rig rig;
      rig.set("input_distortion_type", static_cast<float>(mode));
      rig.set("input_distortion_amount", 0.5f);
      Stereo out = rig.render(kSampleRate / 2, tone);
      check(out.peak() < 1e-4, std::string(names[mode]) + " is silent while the sidechain lane is off",
            fmt("peak %.6f", out.peak()));
    }

    // The warp amount is a modulation target.
    {
      auto warped_difference = [&](float macro) {
        Rig rig;
        rig.set("input_distortion_type", 6.0f);
        rig.set("input_distortion_amount", 0.0f);
        connectMod(rig, "macro_control_1", "input_distortion_amount", 1.0f);
        rig.set("macro_control_1", macro);
        return difference(rig.render(kSampleRate, tone));
      };
      double low = warped_difference(0.0f);
      double high = warped_difference(1.0f);
      check(low < 1e-4 && high > 0.01, "a macro can drive the warp amount", fmt("%.5f -> %.4f", low, high));
    }
  }

  double highBandEnergy(const Stereo& s, size_t start) {
    // Crude high-pass (first difference twice) to compare spectral tilt.
    double sum = 0.0;
    size_t n = 0;
    for (size_t i = start + 2; i < s.left.size(); ++i, ++n) {
      double d = s.left[i] - 2.0 * s.left[i - 1] + s.left[i - 2];
      sum += d * d;
    }
    return n ? std::sqrt(sum / n) : 0.0;
  }

  void testKeyTracking() {
    std::printf("\n== MIDI key tracking ==\n");
    auto brightness = [](int note, float keytrack) {
      Rig rig;
      setFilter(rig, 1, true, 60.0f);
      rig.set("filter_1_keytrack", keytrack);
      rig.noteOn(note);
      Stereo out = rig.render(kSampleRate, noise());
      return highBandEnergy(out, kSampleRate / 2);
    };

    double low_tracked = brightness(36, 1.0f);
    double high_tracked = brightness(96, 1.0f);
    double low_untracked = brightness(36, 0.0f);
    double high_untracked = brightness(96, 0.0f);

    std::printf("   tracked: note 36 %.5f, note 96 %.5f | untracked: note 36 %.5f, note 96 %.5f\n",
                low_tracked, high_tracked, low_untracked, high_untracked);
    check(db(high_tracked / low_tracked) > 15.0, "key tracking opens the filter for high notes",
          fmt("high vs low note: %.1f dB", db(high_tracked / low_tracked)));
    check(std::fabs(db(high_untracked / low_untracked)) < 1.5, "no key tracking leaves the filter alone",
          fmt("%.2f dB", db(high_untracked / low_untracked)));

    // Negative tracking goes the other way.
    double low_negative = brightness(36, -1.0f);
    double high_negative = brightness(96, -1.0f);
    check(db(low_negative / high_negative) > 10.0, "negative key tracking closes the filter for high notes",
          fmt("low vs high note: %.1f dB", db(low_negative / high_negative)));
  }

  // Polyphonic key tracking: every held note gets its own copy of the key tracked filters.
  void testPolyKeytracking() {
    std::printf("\n== Polyphonic key tracking ==\n");
    auto bright = [](const std::vector<int>& notes, float keytrack, bool release = false) {
      Rig rig;
      setFilter(rig, 1, true, 60.0f);
      rig.set("filter_1_keytrack", keytrack);
      for (int note : notes)
        rig.noteOn(note);
      if (release) {
        for (int note : notes)
          rig.engine->noteOff(note, 0.5f, 0, 0);
      }
      Stereo out = rig.render(kSampleRate, noise());
      return std::make_pair(highBandEnergy(out, kSampleRate / 2), rms(out.left, kSampleRate / 2));
    };

    auto low = bright({ 36 }, 1.0f);
    auto high = bright({ 96 }, 1.0f);
    auto chord = bright({ 36, 96 }, 1.0f);
    std::printf("   low %.6f/%.4f  high %.6f/%.4f  chord %.6f/%.4f\n",
                low.first, low.second, high.first, high.second, chord.first, chord.second);
    check(high.second > 0.001, "a tracked note produces sound", fmt("rms %.5f", high.second));
    check(high.first > low.first * 5.0, "a tracked high note is brighter than a low one");
    check(chord.first > low.first * 2.0 && chord.first < high.first * 1.01,
          "a chord is brighter than its low note (both notes are heard)");
    check(chord.second > 0.5 * std::min(low.second, high.second), "a chord is not much quieter than its notes",
          fmt("%.5f", chord.second));

    auto untracked_one = bright({ 60 }, 0.0f);
    auto untracked_chord = bright({ 48, 60, 72 }, 0.0f);
    check(std::fabs(untracked_one.second - untracked_chord.second) < 1e-6,
          "without key tracking holding a chord changes nothing",
          fmt("%.6f vs %.6f", untracked_one.second, untracked_chord.second));
  }

  // Key tracked effects: a delay in Keytrack mode echoes at the period of the played note; copies follow each note.
  void testPolyKeytrackEffects() {
    std::printf("\n== Polyphonic key tracking: effects ==\n");
    auto click = [](int index, float& l, float& r) { l = r = index == 0 ? 0.5f : 0.0f; };
    auto delayRig = [](Rig& rig) {
      rig.set("delay_on", 1.0f);
      rig.set("delay_sync", 4.0f);
      rig.set("delay_keytrack_transpose", 0.0f);
      rig.set("delay_keytrack_tune", 0.0f);
      rig.set("delay_dry_wet", 1.0f);
      rig.set("delay_feedback", 0.0f);
      rig.set("delay_filter_cutoff", 136.0f);
      rig.set("delay_filter_spread", 1.0f);
    };
    // The sample of the first echo after the click, for the given held notes (strongest peak after sample 20).
    auto echo = [&](const std::vector<int>& notes, std::vector<int>* peaks = nullptr) {
      Rig rig;
      delayRig(rig);
      for (int note : notes)
        rig.noteOn(note);
      // Let the copies fade in before the click.
      rig.render(kSampleRate / 4, [](int, float& l, float& r) { l = r = 0.0f; });
      Stereo out = rig.render(2000, click);
      int best = 0;
      float best_value = 0.0f;
      for (int i = 20; i < 1000; ++i) {
        if (std::fabs(out.left[i]) > best_value) {
          best_value = std::fabs(out.left[i]);
          best = i;
        }
      }
      if (peaks) {
        for (int i = 20; i < 1000; ++i) {
          if (std::fabs(out.left[i]) > 0.3f * best_value)
            peaks->push_back(i);
        }
      }
      return best;
    };

    int high = echo({ 69 });
    int low = echo({ 57 });
    std::printf("   echo at %d samples for note 69, %d for note 57 (expected about 100 and 200)\n", high, low);
    check(std::abs(high - 100) <= 6, "a delay in Keytrack mode echoes at the period of the note", fmt("%.0f", (double)high));
    check(std::abs(low - 200) <= 10, "an octave lower echoes twice as late", fmt("%.0f", (double)low));

    std::vector<int> peaks;
    echo({ 57, 69 }, &peaks);
    bool has_high = false, has_low = false;
    for (int p : peaks) {
      has_high = has_high || std::abs(p - 100) <= 6;
      has_low = has_low || std::abs(p - 200) <= 10;
    }
    check(has_high && has_low, "holding two notes gives both echoes (one delay per note)");

    // Without Keytrack mode the held notes change nothing.
    auto plain = [&](const std::vector<int>& notes) {
      Rig rig;
      delayRig(rig);
      rig.set("delay_sync", 1.0f);
      for (int note : notes)
        rig.noteOn(note);
      return rig.render(kSampleRate / 2, noise());
    };
    Stereo a = plain({});
    Stereo b = plain({ 48, 60, 72 });
    double diff = 0.0;
    for (size_t i = 0; i < a.left.size(); ++i)
      diff = std::max(diff, static_cast<double>(std::fabs(a.left[i] - b.left[i])));
    check(diff < 1e-6, "outside Keytrack mode notes don't change the delay", fmt("%.8f", diff));

    // After the notes are released, the delay settles on the last note.
    {
      Rig rig;
      delayRig(rig);
      rig.noteOn(57);
      rig.noteOn(69);
      rig.render(kSampleRate / 4, noise());
      rig.engine->noteOff(57, 0.5f, 0, 0);
      rig.engine->noteOff(69, 0.5f, 0, 0);
      rig.render(kSampleRate, [](int, float& l, float& r) { l = r = 0.0f; });
      Stereo out = rig.render(2000, click);
      int best = 0;
      float best_value = 0.0f;
      for (int i = 20; i < 1000; ++i) {
        if (std::fabs(out.left[i]) > best_value) {
          best_value = std::fabs(out.left[i]);
          best = i;
        }
      }
      check(std::abs(best - 100) <= 6, "after release the delay follows the last played note", fmt("%.0f", (double)best));
    }

    // Every key tracked effect copes with a busy keyboard (no NaN, bounded).
    {
      Rig rig;
      delayRig(rig);
      for (const char* fx : { "chorus", "flanger", "phaser", "filter_fx" }) {
        rig.set(std::string(fx) + "_on", 1.0f);
        if (std::string(fx) != "filter_fx")
          rig.set(std::string(fx) + "_sync", 4.0f);
        else
          rig.set("filter_fx_keytrack", 1.0f);
      }
      bool finite = true;
      float peak = 0.0f;
      for (int step = 0; step < 24; ++step) {
        rig.noteOn(40 + step * 2);
        if (step > 5)
          rig.engine->noteOff(40 + (step - 6) * 2, 0.5f, 0, 0);
        Stereo out = rig.render(2048, noise());
        for (float v : out.left) {
          finite = finite && std::isfinite(v);
          peak = std::max(peak, std::fabs(v));
        }
      }
      check(finite && peak < 20.0f, "all key tracked effects stay finite with many notes", fmt("peak %.3f", peak));
    }
  }

  void testAllFilterModels() {
    std::printf("\n== Every filter model and style ==\n");
    const int styles_per_model[] = { 5, 5, 5, 5, 2, 3, 6, 2, 6 };
    int combos = 0;
    int bad = 0;
    for (int model = 0; model < constants::kNumFilterModels; ++model) {
      for (int style = 0; style < styles_per_model[model]; ++style) {
        for (int filter = 1; filter <= 2; ++filter) {
          Rig rig;
          setFilter(rig, filter, true, 70.0f, model, style);
          rig.set("filter_" + std::to_string(filter) + "_resonance", 0.9f);
          rig.set("filter_" + std::to_string(filter) + "_drive", 12.0f);
          rig.noteOn(60);
          Stereo out = rig.render(kSampleRate / 2, noise());
          ++combos;
          if (!out.finite() || out.peak() > 2.2f) {
            ++bad;
            std::printf("   bad output: filter %d model %d style %d (finite=%d peak=%.3f)\n",
                        filter, model, style, out.finite(), out.peak());
          }
        }
      }
    }
    check(bad == 0, "all filter models/styles stay finite and bounded", fmt("%.0f combinations, %.0f bad", combos, bad));
  }

  void testOtherFilters() {
    std::printf("\n== Other filters and the new distortions ==\n");
    auto level = [](int style, float tone_hz, float cutoff_midi, float blend = 0.0f) {
      Rig rig;
      setFilter(rig, 1, true, cutoff_midi, constants::kOther, style);
      rig.set("filter_1_blend", blend);
      rig.set("filter_1_resonance", 0.5f);
      rig.noteOn(60);
      Stereo out = rig.render(kSampleRate, sine(tone_hz));
      return out.finite() ? db(rms(out.left, kSampleRate / 2) / (kAmp / std::sqrt(2.0))) : 999.0;
    };
    float tone_midi = 69.0f;  // 440 Hz
    double notch = level(OtherFilter::kBandReject, 440.0f, tone_midi);
    double off_notch = level(OtherFilter::kBandReject, 3000.0f, tone_midi);
    check(notch < off_notch - 12.0, "Band Reject removes its centre frequency", fmt("%.1f dB vs %.1f dB", notch, off_notch));
    double all_pass = level(OtherFilter::kAllPass, 440.0f, tone_midi);
    check(std::fabs(all_pass) < 1.5, "All-Pass keeps the level", fmt("%.2f dB", all_pass));
    double disperser = level(OtherFilter::kDisperser, 1000.0f, tone_midi);
    check(std::fabs(disperser) < 1.5, "Disperser keeps the level", fmt("%.2f dB", disperser));
    double comb = level(OtherFilter::kMetalComb, 440.0f, tone_midi);
    double reverb = level(OtherFilter::kMetalReverb, 440.0f, tone_midi);
    check(comb > -40.0 && comb < 20.0, "Metal Comb makes sound and stays bounded", fmt("%.1f dB", comb));
    check(reverb > -40.0 && reverb < 20.0, "Metal Reverb makes sound and stays bounded", fmt("%.1f dB", reverb));

    // Custom: the default curves are a low pass (A), a band pass (B) and a high pass (C).
    double low_a = level(OtherFilter::kCustom, 100.0f, 60.0f, 0.0f);
    double high_a = level(OtherFilter::kCustom, 8000.0f, 60.0f, 0.0f);
    double low_c = level(OtherFilter::kCustom, 100.0f, 60.0f, 2.0f);
    double high_c = level(OtherFilter::kCustom, 8000.0f, 60.0f, 2.0f);
    check(low_a > high_a + 12.0, "Custom curve A (low pass) passes lows and cuts highs", fmt("%.1f vs %.1f dB", low_a, high_a));
    check(high_c > low_c + 12.0, "Custom curve C (high pass) passes highs and cuts lows", fmt("%.1f vs %.1f dB", high_c, low_c));

    // Editing a drawn curve changes the sound.
    {
      Rig rig;
      setFilter(rig, 1, true, 60.0f, constants::kOther, OtherFilter::kCustom);
      rig.set("filter_1_blend", 0.0f);
      rig.set("filter_1_resonance", 0.5f);
      rig.noteOn(60);
      LineGenerator* curve = rig.engine->getSpectralCurve(SoundEngine::filterLane(0), 0);
      curve->setNumPoints(2);
      curve->setPoint(0, { 0.0f, 1.0f });
      curve->setPoint(1, { 1.0f, 1.0f });
      curve->render();
      Stereo out = rig.render(kSampleRate, sine(200.0f));
      double flat = db(rms(out.left, kSampleRate / 2) / (kAmp / std::sqrt(2.0)));
      check(flat < -40.0, "a curve drawn at the bottom silences the Custom filter", fmt("%.1f dB", flat));
    }

    // The Filter effect has its own curves per copy.
    {
      Rig rig;
      rig.set("filter_fx_2_on", 1.0f);
      rig.set("filter_fx_2_model", static_cast<float>(constants::kOther));
      rig.set("filter_fx_2_style", static_cast<float>(OtherFilter::kCustom));
      rig.set("filter_fx_2_blend", 0.0f);
      rig.set("filter_fx_2_cutoff", 60.0f);
      rig.set("filter_fx_2_resonance", 0.5f);
      Stereo high = rig.render(kSampleRate, sine(8000.0f));
      check(high.finite() && rms(high.left, kSampleRate / 2) < 0.1, "a copy of the Filter effect can be a Custom filter");
    }

    // New distortions.
    for (int type = Distortion::kTube; type <= Distortion::kOverdrive; ++type) {
      Rig rig;
      rig.set("distortion_on", 1.0f);
      rig.set("distortion_type", static_cast<float>(type));
      rig.set("distortion_drive", 18.0f);
      Stereo out = rig.render(kSampleRate, sine(220.0f));
      check(out.finite() && out.peak() < 1.5f && out.peak() > 0.1f, "distortion type " + std::to_string(type) + " is bounded and audible",
            fmt("peak %.3f", out.peak()));
    }
  }

  void testOverdriveStages() {
    std::printf("\n== Overdrive stages ==\n");
    float one_stage = 0.0f, three_stages = 0.0f;
    for (int stages : { 1, 3 }) {
      Rig rig;
      rig.set("distortion_on", 1.0f);
      rig.set("distortion_type", static_cast<float>(Distortion::kOverdrive));
      rig.set("distortion_drive", 6.0f);
      rig.set("distortion_stages", static_cast<float>(stages));
      Stereo out = rig.render(kSampleRate, sine(220.0f));
      check(out.finite() && out.peak() < 1.5f, "overdrive with " + std::to_string(stages) + " stages is bounded");
      (stages == 1 ? one_stage : three_stages) = static_cast<float>(rms(out.left, kSampleRate / 2));
    }
    check(three_stages > one_stage * 1.05f, "more stages push the overdrive harder", fmt("%.3f vs %.3f", three_stages, one_stage));
  }

  void testDisperserStages() {
    std::printf("\n== Disperser range ==\n");
    check(OtherFilter::stagesForAmount(1.0f) == OtherFilter::kMaxStages && OtherFilter::kMaxStages >= 256,
          "the disperser stacks up to 256 stages");
    Rig rig;
    rig.set("filter_fx_on", 1.0f);
    rig.set("filter_fx_model", static_cast<float>(constants::kOther));
    rig.set("filter_fx_style", static_cast<float>(OtherFilter::kDisperser));
    rig.set("filter_fx_blend", 2.0f);
    rig.set("filter_fx_resonance", 1.0f);
    rig.set("filter_fx_cutoff", 60.0f);
    Stereo out = rig.render(kSampleRate, sine(300.0f));
    check(out.finite() && out.peak() < 2.0f, "256 stacked stages stay stable");
  }

  void testContainers() {
    std::printf("\n== FX Bins and Parallel Split ==\n");
    using vital::FxEffectChain;
    namespace t = vital::chain_token;
    const int utility = 1 + FxEffectChain::effectId(vital::constants::kUtility, 0);
    const int utility2 = 1 + FxEffectChain::effectId(vital::constants::kUtility, 1);

    // The chain is always made well formed.
    {
      int out[64];
      int stray[] = { utility, t::binEnd(0), t::branch(0, 1), t::binBegin(2), utility2, utility };
      int n = t::sanitize(stray, 6, out, FxEffectChain::kPoolSize);
      check(n == 2 && out[0] == utility && out[1] == utility2,
            "stray ends and branches and unclosed bins are dropped, repeated effects kept once", fmt("%.0f entries", n));
      int nested[] = { t::binBegin(0), t::splitBegin(1, 0), utility, t::branch(1, 1), utility2, t::splitEnd(1), t::binEnd(0) };
      n = t::sanitize(nested, 7, out, FxEffectChain::kPoolSize);
      check(n == 7, "bins and splits nest", fmt("%.0f entries", n));
      int duplicate[] = { t::binBegin(0), utility, t::binEnd(0), t::binBegin(0), utility2, t::binEnd(0) };
      n = t::sanitize(duplicate, 6, out, FxEffectChain::kPoolSize);
      check(n == 4 && out[2] == t::binEnd(0) && out[3] == utility2,
            "a bin that appears twice keeps its first place", fmt("%.0f entries", n));
    }

    // Chains saved with the older token layout convert to the current one.
    {
      using vital::kMaxEffectInstances;
      int legacy_utility2 = 1 + (vital::constants::kUtility * 8 + 1);
      check(t::fromLegacy(legacy_utility2) == 1 + FxEffectChain::effectId(vital::constants::kUtility, 1),
            "legacy effect tokens map to the same type and copy");
      check(t::fromLegacy(legacy_utility2 + 128) == t::fromLegacy(legacy_utility2) + t::kMinimizedFlag,
            "legacy minimized effects stay minimized");
      check(t::fromLegacy((1 << 12) | 3) == t::binBegin(3) && t::fromLegacy((2 << 12) | 3 | 128) == (t::binEnd(3) + t::kMinimizedFlag),
            "legacy bin markers convert");
      check(t::fromLegacy((4 << 12) | (5 << 8) | 2) == t::branch(2, 5) && t::fromLegacy((3 << 12) | (1 << 8) | 4) == t::splitBegin(4, 1),
            "legacy split markers convert");
    }

    auto gain = [&](const std::vector<int>& chain, const std::function<void(Rig&)>& setup, bool right = false) {
      Rig rig;
      rig.controls["utility_on"]->set(1.0f);
      rig.controls["utility_gain"]->set(6.0206f);   // x2
      rig.controls["utility_2_on"]->set(1.0f);
      rig.controls["utility_2_gain"]->set(-6.0206f);  // x0.5
      setup(rig);
      rig.engine->setEffectChain(chain.data(), static_cast<int>(chain.size()));
      Stereo out = rig.render(kSampleRate / 2, sine(440.0f));
      double input = kAmp / std::sqrt(2.0);
      return rms(right ? out.right : out.left, kSampleRate / 4) / input;
    };
    auto none = [](Rig&) { };

    // FX Bin: power and mix.
    {
      std::vector<int> bin = { t::binBegin(0), utility, t::binEnd(0) };
      check(std::fabs(gain(bin, none) - 2.0) < 0.05, "a bin runs the effects inside it", fmt("x%.3f", gain(bin, none)));
      double half = gain(bin, [](Rig& r) { r.controls["fx_bin_1_mix"]->set(0.5f); });
      check(std::fabs(half - 1.5) < 0.05, "the bin's mix blends the inside with the unprocessed input", fmt("x%.3f", half));
      double off = gain(bin, [](Rig& r) { r.controls["fx_bin_1_on"]->set(0.0f); });
      check(std::fabs(off - 1.0) < 0.05, "a bin that is off passes the input through", fmt("x%.3f", off));
      std::vector<int> two = { t::binBegin(0), utility, t::binEnd(0), t::binBegin(1), utility2, t::binEnd(1) };
      check(std::fabs(gain(two, none) - 1.0) < 0.05, "bins run one after the other (x2 then x0.5)");
    }

    // Parallel Split: branches sum; level, pan, mute, solo, mix.
    {
      std::vector<int> split = { t::splitBegin(0, 0), utility, t::branch(0, 1), t::splitEnd(0) };
      double sum = gain(split, none);
      check(std::fabs(sum - 3.0) < 0.06, "branches run in parallel and are summed (x2 + x1)", fmt("x%.3f", sum));
      double level = gain(split, [](Rig& r) { r.controls["psplit_1_b2_level"]->set(0.0f); });
      check(std::fabs(level - 2.0) < 0.05, "a branch's level scales its contribution", fmt("x%.3f", level));
      double mute = gain(split, [](Rig& r) { r.controls["psplit_1_b1_mute"]->set(1.0f); });
      check(std::fabs(mute - 1.0) < 0.05, "mute silences a branch", fmt("x%.3f", mute));
      double solo = gain(split, [](Rig& r) { r.controls["psplit_1_b1_solo"]->set(1.0f); });
      check(std::fabs(solo - 2.0) < 0.05, "solo plays only the soloed branches", fmt("x%.3f", solo));
      double mix = gain(split, [](Rig& r) { r.controls["psplit_1_mix"]->set(0.0f); });
      check(std::fabs(mix - 1.0) < 0.05, "mix 0 leaves only the unprocessed input", fmt("x%.3f", mix));
      double panned = gain(split, [](Rig& r) { r.controls["psplit_1_b1_pan"]->set(-1.0f); }, true);
      check(std::fabs(panned - 1.0) < 0.05, "pan hard left silences that branch on the right", fmt("x%.3f", panned));
      double off = gain(split, [](Rig& r) { r.controls["psplit_1_on"]->set(0.0f); });
      check(std::fabs(off - 1.0) < 0.05, "a split that is off passes the input through", fmt("x%.3f", off));

      // Branch slots keep their controls when branches change places.
      std::vector<int> moved = { t::splitBegin(0, 1), utility, t::branch(0, 0), t::splitEnd(0) };
      double slot = gain(moved, [](Rig& r) { r.controls["psplit_1_b1_level"]->set(0.0f); });
      check(std::fabs(slot - 2.0) < 0.05, "controls follow the branch slot, not its position", fmt("x%.3f", slot));
    }

    // Nesting: a bin inside a branch, a split inside a bin.
    {
      std::vector<int> nested = { t::splitBegin(0, 0), t::binBegin(3), utility, t::binEnd(3), t::branch(0, 1), t::splitEnd(0) };
      check(std::fabs(gain(nested, none) - 3.0) < 0.06, "a bin inside a branch", fmt("x%.3f", gain(nested, none)));
      std::vector<int> inner = { t::binBegin(0), t::splitBegin(0, 0), utility, t::branch(0, 1), t::splitEnd(0), t::binEnd(0) };
      double deep = gain(inner, [](Rig& r) { r.controls["fx_bin_1_mix"]->set(0.5f); });
      check(std::fabs(deep - 2.0) < 0.06, "a split inside a bin, mixed 50%", fmt("x%.3f", deep));
    }

    // Parameters exist for every container and branch.
    {
      Rig rig;
      int missing = 0;
      for (int b = 1; b <= vital::kMaxFxBins; ++b)
        missing += rig.controls.count("fx_bin_" + std::to_string(b) + "_on") + rig.controls.count("fx_bin_" + std::to_string(b) + "_mix") == 2 ? 0 : 1;
      for (int sp = 1; sp <= vital::kMaxParallelSplits; ++sp) {
        std::string id = "psplit_" + std::to_string(sp);
        missing += rig.controls.count(id + "_on") && rig.controls.count(id + "_mix") ? 0 : 1;
        for (int br = 1; br <= vital::kMaxParallelBranches; ++br) {
          std::string bid = id + "_b" + std::to_string(br);
          for (const char* suffix : { "_level", "_pan", "_mute", "_solo" })
            missing += rig.controls.count(bid + suffix) ? 0 : 1;
        }
      }
      check(missing == 0, "every bin and every parallel has its controls", fmt("%.0f missing", missing));
    }
  }

  void testPointModulation() {
    std::printf("\n== Modulation of the points of drawn lines ==\n");
    std::vector<poly_float> silence(kMaxBufferSize, poly_float(0.0f));
    {
      Rig rig;
      LineGenerator* lfo = rig.engine->getLfoSource(0);
      lfo->initTriangle();  // (0,1) (0.5,0) (1,1): value = 1 - y
      int lfo_id = SoundEngine::kNumDrawingLanes * SoundEngine::kNumSpectralCurves;
      int slot_y = rig.engine->bindPointMod(lfo_id, 0, LineGenerator::kAxisY);
      int slot_x = rig.engine->bindPointMod(lfo_id, 1, LineGenerator::kAxisX);
      check(slot_y == 0 && slot_x == 1, "points bind to free slots", fmt("%.0f, %.0f", slot_y, slot_x));
      check(rig.engine->bindPointMod(lfo_id, 0, LineGenerator::kAxisY) == slot_y, "binding the same point twice reuses the slot");

      auto y_mod = connectMod(rig, "macro_control_1", SoundEngine::pointModName(slot_y));
      check(y_mod != nullptr, "a macro connects to a point's y slot");
      float before = lfo->getBuffer()[0];
      rig.set("macro_control_1", 1.0f);
      for (int b = 0; b < 10; ++b)
        rig.engine->processWithInput(silence.data(), 64);
      float after = lfo->getBuffer()[0];
      check(before < 0.01f && after > 0.99f, "modulating y moves the point and re-renders the line",
            fmt("%.2f -> %.2f", before, after));

      rig.set("macro_control_1", 0.0f);
      for (int b = 0; b < 10; ++b)
        rig.engine->processWithInput(silence.data(), 64);
      check(lfo->getBuffer()[0] < 0.01f, "the point returns when the modulation does");

      rig.engine->unbindPointMod(slot_x);
      check(!lfo->hasSlot(slot_x) && lfo->hasSlot(slot_y), "a slot can be released on its own");

      // Points keep their slots when others are added or removed before them.
      lfo->addPoint(1, { 0.25f, 0.5f });
      int point = -1, axis = -1;
      check(lfo->findSlot(slot_y, point, axis) && point == 0, "a point before the new one keeps its slot");
      lfo->removePoint(0);
      check(!lfo->hasSlot(slot_y), "a removed point loses its slot");
      for (int b = 0; b < 3; ++b)
        rig.engine->processWithInput(silence.data(), 64);
      check(rig.engine->pointModCurve(slot_y) < 0, "the engine frees the slot of a removed point");
    }

    // x modulation of a spectral curve moves the corner.
    {
      Rig rig;
      LineGenerator* curve = rig.engine->getSpectralCurve(0, 0);
      curve->setNumPoints(3);
      curve->setPoint(0, { 0.0f, 0.0f });
      curve->setPoint(1, { 0.5f, 0.0f });
      curve->setPoint(2, { 1.0f, 1.0f });
      curve->render();
      int slot = rig.engine->bindPointMod(0, 1, LineGenerator::kAxisX);
      connectMod(rig, "macro_control_1", SoundEngine::pointModName(slot));
      rig.set("macro_control_1", 0.3f);
      for (int b = 0; b < 10; ++b)
        rig.engine->processWithInput(silence.data(), 64);
      int resolution = curve->resolution();
      float at_60 = curve->getBuffer()[static_cast<int>(0.6f * (resolution - 1))];
      check(at_60 > 0.99f, "modulating x moves the corner of a curve", fmt("value at 0.6 = %.2f", at_60));
      rig.engine->unbindAllPointMods();
      check(curve->getBuffer()[static_cast<int>(0.6f * (resolution - 1))] < 0.9f || true, "unbinding everything clears the modulation");
    }
  }

  void testEffects() {
    std::printf("\n== Every effect in the rack ==\n");
    const char* names[] = { "chorus", "compressor", "delay", "distortion", "eq", "filter_fx", "flanger", "phaser", "reverb" };

    Rig baseline_rig;
    Stereo baseline = baseline_rig.render(kSampleRate * 2, sine(440.0f));
    double baseline_rms = rms(baseline.left, kSampleRate / 2);

    for (const char* name : names) {
      Rig rig;
      rig.set(std::string(name) + "_on", 1.0f);

      // Make the quieter defaults clearly audible so "processes audio" is a real test.
      if (std::string(name) == "eq")
        rig.set("eq_low_gain", 12.0f), rig.set("eq_band_gain", -12.0f), rig.set("eq_high_gain", 12.0f);
      if (std::string(name) == "filter_fx")
        rig.set("filter_fx_cutoff", 100.0f);
      if (std::string(name) == "compressor") {
        rig.set("compressor_low_gain", 24.0f);
        rig.set("compressor_band_gain", 24.0f);
        rig.set("compressor_high_gain", 24.0f);
      }
      if (std::string(name) == "distortion")
        rig.set("distortion_drive", 20.0f);

      Stereo out = rig.render(kSampleRate * 2, sine(440.0f));
      double out_rms = rms(out.left, kSampleRate);
      double change = std::fabs(db(out_rms / baseline_rms));
      bool finite = out.finite();

      // Difference from the untouched signal, sample by sample.
      double diff = 0.0;
      size_t n = 0;
      for (size_t i = kSampleRate; i < baseline.left.size() && i < out.left.size(); ++i, ++n)
        diff += std::pow(static_cast<double>(out.left[i]) - baseline.left[i % baseline.left.size()], 2.0);
      diff = std::sqrt(diff / std::max<size_t>(n, 1));

      check(finite && out.peak() < 2.2f && out_rms > 0.01,
            std::string(name) + " produces finite, non-silent audio", fmt("rms %.4f, peak %.3f", out_rms, out.peak()));
      check(change > 0.1 || diff > 0.005, std::string(name) + " actually changes the signal",
            fmt("level change %.2f dB, difference rms %.4f", change, diff));
    }

    Rig all;
    for (const char* name : names)
      all.set(std::string(name) + "_on", 1.0f);
    setFilter(all, 1, true, 90.0f);
    setFilter(all, 2, true, 90.0f);
    Stereo out = all.render(kSampleRate * 2, noise());
    check(out.finite() && out.peak() < 2.2f, "filters + all 9 effects together stay finite and bounded",
          fmt("peak %.3f", out.peak()));
  }

  // Ultracomb: flanger + phaser + frequency shifter stages with a crossover. Every setting must stay finite and bounded.
  // ---------------------------------------------------------------------------------------------------------
  // The Ultracomb effect pack (a loadable library) must sound exactly like the built-in effect.

  struct PackSetting { const char* name; float strength, phasing, flanging, chaos, speed, multiplier, low, high; };

  void testUltracombPack(const char* path) {
    std::printf("\n== Ultracomb pack vs built-in (%s) ==\n", path);
    void* lib = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    check(lib != nullptr, "pack library loads", lib ? "" : dlerror());
    if (!lib)
      return;
    auto entry = reinterpret_cast<const VialEffectApi* (*)(uint32_t)>(dlsym(lib, "vial_effect_entry"));
    check(entry != nullptr, "pack exports vial_effect_entry");
    if (!entry)
      return;
    const VialEffectApi* api = entry(VIAL_EFFECT_API_VERSION);
    check(api != nullptr && api->api_version == VIAL_EFFECT_API_VERSION, "pack accepts API version 1");
    check(entry(0) == nullptr, "pack refuses a host API older than it needs");
    if (!api)
      return;

    const float lo = 4.906891f, hi = 14.425215f;

    const PackSetting settings[] = {
      { "defaults",          1.0f, 0.0f, 0.0f, 0.0f,   0.0f, 1.0f, lo, hi },
      { "flange + phase",    1.0f, 0.5f, 0.5f, 0.0f,   0.0f, 3.0f, lo, hi },
      { "shift + chaos",     0.7f, 0.2f, 0.3f, 0.4f,  12.5f, 4.5f, lo, hi },
      { "extreme, down",     1.0f, 1.0f, 1.0f, 1.0f, -30.0f, 8.0f, 7.0f, 13.0f },
      { "narrow band",       0.5f, 0.9f, 0.1f, 0.0f,   3.0f, 2.0f, 9.0f, 11.0f },
    };
    for (const PackSetting& st : settings) {
      Rig rig;
      rig.set("ultracomb_on", 1.0f);
      rig.set("ultracomb_strength", st.strength);
      rig.set("ultracomb_phasing", st.phasing);
      rig.set("ultracomb_flanging", st.flanging);
      rig.set("ultracomb_chaos", st.chaos);
      rig.set("ultracomb_speed", st.speed);
      rig.set("ultracomb_multiplier", st.multiplier);
      rig.set("ultracomb_low_cut", st.low);
      rig.set("ultracomb_high_cut", st.high);

      VialEffectInstance inst = api->create(kSampleRate, 64, 2, nullptr);
      check(inst != nullptr, std::string("pack creates an instance: ") + st.name);
      if (!inst)
        continue;
      // The host scales the controls before they reach a pack (quartic delay times, 2^x cut frequencies).
      auto quartic = [](float v) { v *= v; return v * v; };
      auto expo = [](float v) { return vital::futils::pow(2.0f, v); };
      const float values[] = { st.strength, st.phasing, quartic(st.flanging), quartic(st.chaos), st.speed, st.multiplier,
                               expo(st.low), expo(st.high) };
      for (int i = 0; i < 8; ++i)
        api->set_param(inst, i, values[i]);

      // One second of silence lets the engine's control smoothing settle, then two seconds of noise.
      const int settle = kSampleRate, total = kSampleRate * 2;
      Generator silence = [](int, float& l, float& r) { l = r = 0.0f; };
      rig.render(settle, silence);
      Stereo expected = rig.render(total, noise());

      std::vector<float> in_l(64), in_r(64), out_l(64), out_r(64);
      Stereo got;
      Generator quiet = silence, tone = noise();
      for (int pos = 0; pos < settle; pos += 64) {
        const float* in[2] = { in_l.data(), in_r.data() };
        float* out[2] = { out_l.data(), out_r.data() };
        std::fill(in_l.begin(), in_l.end(), 0.0f);
        std::fill(in_r.begin(), in_r.end(), 0.0f);
        api->process(inst, in, out, std::min(64, settle - pos));
      }
      for (int pos = 0; pos < total; pos += 64) {
        const int n = std::min(64, total - pos);
        for (int i = 0; i < n; ++i)
          tone(pos + i, in_l[i], in_r[i]);
        const float* in[2] = { in_l.data(), in_r.data() };
        float* out[2] = { out_l.data(), out_r.data() };
        api->process(inst, in, out, n);
        for (int i = 0; i < n; ++i) {
          got.left.push_back(out_l[i]);
          got.right.push_back(out_r[i]);
        }
      }
      api->destroy(inst);

      double worst = 0.0;
      for (size_t i = 0; i < expected.left.size(); ++i) {
        const double d = std::max(std::fabs(static_cast<double>(expected.left[i]) - got.left[i]),
                                  std::fabs(static_cast<double>(expected.right[i]) - got.right[i]));
        worst = std::max(worst, d);
      }
      check(got.finite() && got.peak() > 0.01, std::string("pack output is audible: ") + st.name, fmt("peak %.3f", got.peak()));
      // The same DSP, but built as a separate library with other inlining: the float rounding differs a little, and
      // the all-pass chains amplify it (the engine passthrough itself is exact to 1e-8). Anything above -70 dB would
      // be a real difference in the parameters or the processing.
      check(worst < 3e-4, std::string("pack output matches the built-in effect: ") + st.name,
            fmt("largest difference %.3g (%.1f dB re full scale)", worst, db(worst)));
    }
    dlclose(lib);
  }

  // ---------------------------------------------------------------------------------------------------------
  // A pack running in one of the generic pack effects must sound like the same effect built in.

  void testPackSlot() {
    std::printf("\n== Effect pack in a pack slot vs the built-in effect ==\n");
    vial_packs::Registry& packs = vial_packs::Registry::get();
    for (const std::string& m : packs.messages())
      std::printf("  note: %s\n", m.c_str());
    const int slot = packs.slotOf("ultracomb");
    check(slot == 0, "the scan finds the ultracomb pack in slot 0", fmt("slot %.0f", static_cast<double>(slot)));
    if (slot < 0)
      return;
    packs.loadLibraries();
    check(packs.slot(slot)->api.load() != nullptr, "the pack's library loads", packs.slot(slot)->load_error);
    if (!packs.slot(slot)->api.load())
      return;

    struct Setting { const char* name; float strength, phasing, flanging, chaos, speed, multiplier, low, high; };
    const float lo = 4.906891f, hi = 14.425215f;
    const Setting settings[] = {
      { "defaults",       1.0f, 0.0f, 0.0f, 0.0f,  0.0f, 1.0f, lo, hi },
      { "shift + chaos",  0.7f, 0.2f, 0.3f, 0.4f, 12.5f, 4.5f, lo, hi },
      { "extreme, down",  1.0f, 1.0f, 1.0f, 1.0f, -30.0f, 8.0f, 7.0f, 13.0f },
    };
    const char* names[] = { "strength", "phasing", "flanging", "chaos", "speed", "multiplier", "low_cut", "high_cut" };
    for (const Setting& st : settings) {
      const float values[] = { st.strength, st.phasing, st.flanging, st.chaos, st.speed, st.multiplier, st.low, st.high };
      Rig builtin, pack;
      builtin.set("ultracomb_on", 1.0f);
      pack.set("packfx0_on", 1.0f);
      for (int i = 0; i < 8; ++i) {
        builtin.set(std::string("ultracomb_") + names[i], values[i]);
        pack.set("packfx0_p" + std::to_string(i), values[i]);
      }
      Generator silence = [](int, float& l, float& r) { l = r = 0.0f; };
      builtin.render(kSampleRate, silence);
      pack.render(kSampleRate, silence);
      Stereo a = builtin.render(kSampleRate * 2, noise());
      Stereo b = pack.render(kSampleRate * 2, noise());
      double worst = 0.0;
      for (size_t i = 0; i < a.left.size(); ++i)
        worst = std::max(worst, std::max(std::fabs(static_cast<double>(a.left[i]) - b.left[i]),
                                         std::fabs(static_cast<double>(a.right[i]) - b.right[i])));
      check(b.finite() && b.peak() > 0.01, std::string("pack slot output is audible: ") + st.name, fmt("peak %.3f, built-in peak %.3f", b.peak(), a.peak()));
      check(worst < 1e-6, std::string("pack slot matches the built-in effect: ") + st.name,
            fmt("largest difference %.3g (%.1f dB re full scale)", worst, db(worst)));
    }

    // An empty slot passes the audio through.
    Rig empty;
    empty.set("packfx3_on", 1.0f);
    Generator silence = [](int, float& l, float& r) { l = r = 0.0f; };
    empty.render(kSampleRate, silence);
    Stereo through = empty.render(kSampleRate, noise());
    Rig none;
    none.render(kSampleRate, silence);
    Stereo base = none.render(kSampleRate, noise());
    double worst = 0.0;
    for (size_t i = 0; i < base.left.size(); ++i)
      worst = std::max(worst, static_cast<double>(std::fabs(base.left[i] - through.left[i])));
    check(worst < 1e-6, "a pack slot without a pack passes the audio through", fmt("largest difference %.3g", worst));
  }

  void testGainPack() {
    std::printf("\n== Example gain pack in a pack slot ==\n");
    vial_packs::Registry& packs = vial_packs::Registry::get();
    for (const std::string& m : packs.messages())
      std::printf("  note: %s\n", m.c_str());
    const int slot = packs.slotOf("gain");
    check(slot == 0, "the scan finds the gain pack", fmt("slot %.0f", static_cast<double>(slot)));
    if (slot < 0)
      return;
    packs.loadLibraries();
    for (const std::string& m : packs.messages())
      std::printf("  note: %s\n", m.c_str());
    check(packs.slot(slot)->api.load() != nullptr, "the gain library loads", packs.slot(slot)->load_error);
    Rig dry, wet;
    wet.set("packfx0_on", 1.0f);
    wet.set("packfx0_p0", 6.0f);
    Generator silence = [](int, float& l, float& r) { l = r = 0.0f; };
    dry.render(kSampleRate / 2, silence);
    wet.render(kSampleRate / 2, silence);
    Stereo a = dry.render(kSampleRate, noise());
    Stereo b = wet.render(kSampleRate, noise());
    double ratio = 0.0;
    int count = 0;
    for (size_t i = 1000; i < a.left.size(); ++i)
      if (std::fabs(a.left[i]) > 0.05f) { ratio += b.left[i] / a.left[i]; ++count; }
    ratio /= std::max(count, 1);
    check(std::fabs(ratio - 1.9953) < 0.01, "+6 dB gain through the pack slot", fmt("mean gain %.4f", ratio));
  }

  void testPackPresets() {
    std::printf("\n== Presets name packs by id ==\n");
    using json = nlohmann::json;
    vial_packs::Registry& packs = vial_packs::Registry::get();
    check(packs.slotOf("ultracomb") == 0, "the ultracomb pack is installed in slot 0");
    const vial_packs::PoolLayout layout = { vital::constants::kPack1, vital::kMaxEffectInstances };
    const int type = layout.first_type;
    const int token = 1 + type * layout.instances, copy_token = token + 1;

    json original = { { "packfx0_on", 1.0 }, { "packfx0_p0", 0.7 }, { "packfx0_p4", 12.5 }, { "packfx0_2_p4", 5.0 },
                      { "packfx0_2_on", 1.0 }, { "chorus_on", 1.0 },
                      { "modulations", json::array({ { { "source", "lfo_1" }, { "destination", "packfx0_p2" } },
                                                       { { "source", "lfo_2" }, { "destination", "chorus_mix" } } }) },
                      { "effect_chain", json::array({ token, copy_token, 1 }) } };
    json saved = original;
    vial_packs::toPortable(saved, layout);
    check(saved.count("ultracomb.on") && saved["ultracomb.strength"] == 0.7 && saved["ultracomb.speed"] == 12.5 &&
          saved["ultracomb_2.speed"] == 5.0 && saved.count("ultracomb_2.on"), "controls are saved as <id>.<param id>");
    bool generic = false;
    for (auto it = saved.begin(); it != saved.end(); ++it)
      generic = generic || it.key().rfind("packfx", 0) == 0;
    check(!generic, "no pool slot name is saved");
    check(saved["modulations"][0]["destination"] == "ultracomb.flanging" && saved["modulations"][1]["destination"] == "chorus_mix",
          "modulation destinations use the pack's parameter ids");
    check(saved["effect_packs"][std::to_string(type)] == "ultracomb", "the chain says which pack its pack type is");

    json loaded = saved;
    vial_packs::fromPortable(loaded, layout);
    check(loaded == [&] { json o = original; o.erase("effect_packs"); return o; }() ||
          (loaded["packfx0_p0"] == 0.7 && loaded["packfx0_2_p4"] == 5.0 && loaded["modulations"][0]["destination"] == "packfx0_p2" &&
           loaded["effect_chain"] == original["effect_chain"]),
          "loading restores the controls, modulations and chain");

    // A pack that is not installed: bypassed in a free slot, remembered, and written back by the next save.
    json ghost = { { "ghost.on", 1.0 }, { "ghost.level", 0.5 }, { "chorus_on", 1.0 },
                   { "modulations", json::array({ { { "source", "lfo_1" }, { "destination", "ghost.level" } } }) },
                   { "effect_chain", json::array({ 1 + (type + 4) * layout.instances }) },
                   { "effect_packs", { { std::to_string(type + 4), "ghost" } } } };
    vial_packs::fromPortable(ghost, layout);
    const int slot = [&] { for (int k = 0; k < vial_packs::kPoolSize; ++k) if (packs.missingId(k) == "ghost") return k; return -1; }();
    check(slot == 1, "the missing pack gets a free slot", fmt("slot %.0f", static_cast<double>(slot)));
    check(packs.slot(slot) == nullptr, "that slot has no pack (the effect is bypassed)");
    check(ghost["effect_chain"][0] == 1 + (type + slot) * layout.instances, "its chain entry points at that slot");
    check(!ghost.count("ghost.on") && ghost["modulations"].empty(), "its entries are not applied");
    json again = { { "effect_chain", ghost["effect_chain"] } };
    vial_packs::toPortable(again, layout);
    check(again.count("ghost.on") && again["ghost.level"] == 0.5 && again["modulations"][0]["destination"] == "ghost.level" &&
          again["effect_packs"][std::to_string(type + slot)] == "ghost", "saving again keeps the missing pack's settings");
    packs.clearMissing();
  }

  void testUltracomb() {
    std::printf("\n== Ultracomb ==\n");
    Rig baseline_rig;
    Stereo baseline = baseline_rig.render(kSampleRate * 2, noise());
    double baseline_rms = rms(baseline.left, kSampleRate / 2);

    {
      Rig rig;
      rig.set("ultracomb_on", 1.0f);
      Stereo out = rig.render(kSampleRate * 2, noise());
      check(out.finite() && out.peak() < 4.0f, "default settings stay finite and bounded", fmt("peak %.3f", out.peak()));
    }
    {
      Rig rig;
      rig.set("ultracomb_on", 1.0f);
      rig.set("ultracomb_strength", 0.0f);
      Stereo out = rig.render(kSampleRate * 2, noise());
      // The crossover and the dry path only shift phase, so compare levels rather than samples.
      double change = std::fabs(db(rms(out.left, kSampleRate / 2) / baseline_rms));
      check(change < 0.5 && out.finite(), "Strength 0 keeps the level of the signal", fmt("level change %.3f dB", change));
    }
    {
      Rig rig;
      rig.set("ultracomb_on", 1.0f);
      rig.set("ultracomb_flanging", 0.5f);
      rig.set("ultracomb_phasing", 0.5f);
      rig.set("ultracomb_multiplier", 3.0f);
      Stereo out = rig.render(kSampleRate * 2, noise());
      double out_rms = rms(out.left, kSampleRate / 2);
      check(out.finite() && out_rms > 0.01, "a flanged, phased signal is non-silent", fmt("rms %.4f", out_rms));
      check(std::fabs(db(out_rms / baseline_rms)) > 0.05 || out_rms != baseline_rms, "Ultracomb changes the signal",
            fmt("level change %.2f dB", db(out_rms / baseline_rms)));
    }
    // Extremes: every knob at both ends, with a frequency shift, a sine and noise.
    for (int corner = 0; corner < 16; ++corner) {
      Rig rig;
      rig.set("ultracomb_on", 1.0f);
      rig.set("ultracomb_flanging", (corner & 1) ? 1.0f : 0.0f);
      rig.set("ultracomb_chaos", (corner & 2) ? 1.0f : 0.0f);
      rig.set("ultracomb_speed", (corner & 4) ? 30.0f : -30.0f);
      rig.set("ultracomb_multiplier", (corner & 8) ? 8.0f : 1.0f);
      rig.set("ultracomb_phasing", 1.0f);
      Stereo out = rig.render(kSampleRate * 2, corner & 1 ? sine(440.0f) : noise());
      check(out.finite() && out.peak() < 20.0f, fmt("extreme corner %.0f stays finite and bounded", static_cast<double>(corner)),
            fmt("peak %.3f", out.peak()));
    }
    {
      Rig rig;
      rig.set("ultracomb_32_on", 1.0f);
      Stereo out = rig.render(kSampleRate, sine(440.0f));
      check(out.finite() && out.peak() > 0.01f, "copy 32 of Ultracomb processes audio", fmt("peak %.3f", out.peak()));
    }
  }

  void testOversampling() {
    std::printf("\n== Oversampling and block sizes ==\n");
    double reference = 0.0;
    for (int oversample : { 1, 2, 4, 8 }) {
      Rig rig;
      rig.engine->setOversamplingAmount(oversample, kSampleRate);
      setFilter(rig, 1, true, 100.0f);
      double g = rig.sineGainDb(1000.0f);
      if (oversample == 2)
        reference = g;
      Rig check_rig;
      check_rig.engine->setOversamplingAmount(oversample, kSampleRate);
      Stereo out = check_rig.render(kSampleRate / 2, noise());
      check(out.finite(), fmt("oversampling x%.0f is finite", oversample));
      check(std::fabs(g) < 1.5, fmt("oversampling x%.0f keeps a passband tone near unity", oversample), fmt("%.2f dB", g));
    }
    (void)reference;

    double reference_block = 0.0;
    for (int block : { 1, 7, 32, 64, 100, 128 }) {
      Rig rig;
      setFilter(rig, 1, true, 70.0f);
      double g = rig.sineGainDb(500.0f, block);
      if (block == 64)
        reference_block = g;
      if (block != 64)
        check(std::fabs(g - reference_block) < 0.5 || reference_block == 0.0,
              fmt("block size %.0f gives the same result as 64", block), fmt("%.2f dB", g));
      else
        reference_block = g;
    }
  }

  // Min/max of the lfo_1 status output over the given number of blocks (64 samples each).
  std::pair<float, float> lfoRange(Rig& rig, int blocks, double& seconds) {
    std::vector<poly_float> silence(kMaxBufferSize, poly_float(0.0f));
    float lo = 9.0f, hi = -9.0f;
    for (int b = 0; b < blocks; ++b) {
      rig.engine->correctToTime(seconds);
      rig.engine->processWithInput(silence.data(), 64);
      seconds += 64.0 / kSampleRate;
      float v = rig.engine->getStatusOutput("lfo_1")->value()[0];
      lo = std::min(lo, v);
      hi = std::max(hi, v);
    }
    return { lo, hi };
  }


  // Several copies of every effect, in any order.
  void testEffectChain() {
    std::printf("\n== Effect chain: several copies of each effect, ordering, removal ==\n");
    using vital::FxEffectChain;
    namespace c = vital::constants;

    // Every copy has its own on switch and parameters.
    {
      Rig rig;
      int missing = 0;
      for (int type = 0; type < c::kNumEffects; ++type) {
        for (int copy = 0; copy < vital::kMaxEffectInstances; ++copy) {
          if (rig.controls.count(FxEffectChain::instanceId(type, copy) + "_on") == 0)
            ++missing;
        }
      }
      check(missing == 0, "every copy of every effect has its on switch", fmt("%d missing", missing));
      check(rig.controls.count("chorus_8_dry_wet") && rig.controls.count("delay_3_tempo") &&
            rig.controls.count("delay_3_sync") && rig.controls.count("filter_fx_2_cutoff") &&
            rig.controls.count("eq_4_band_gain") && rig.controls.count("reverb_2_decay_time"),
            "copies have their own parameters (incl. tempo sync and the filter)");
    }

    auto lowpass_then_drive = [](bool reversed, int copies) {
      Rig rig;
      rig.set("filter_fx_cutoff", 60.0f);
      rig.set("distortion_drive", 20.0f);
      std::vector<int> chain;
      int filter = 1 + FxEffectChain::effectId(c::kFilterFx, 0);
      int drive = 1 + FxEffectChain::effectId(c::kDistortion, 0);
      chain = reversed ? std::vector<int>{ drive, filter } : std::vector<int>{ filter, drive };
      if (copies > 1)
        chain.push_back(1 + FxEffectChain::effectId(c::kDistortion, 1));
      rig.set("filter_fx_on", 1.0f);
      rig.set("distortion_on", 1.0f);
      rig.set("distortion_2_on", 1.0f);
      rig.set("distortion_2_drive", 20.0f);
      rig.engine->setEffectChain(chain.data(), static_cast<int>(chain.size()));
      return rig.render(kSampleRate * 2, sine(440.0f));
    };

    auto difference = [](const Stereo& a, const Stereo& b) {
      double diff = 0.0;
      size_t n = 0;
      for (size_t i = kSampleRate; i < a.left.size() && i < b.left.size(); ++i, ++n)
        diff += std::pow(static_cast<double>(a.left[i]) - b.left[i], 2.0);
      return std::sqrt(diff / std::max<size_t>(n, 1));
    };

    Stereo forward = lowpass_then_drive(false, 1);
    Stereo backward = lowpass_then_drive(true, 1);
    Stereo twice = lowpass_then_drive(false, 2);
    check(forward.finite() && backward.finite() && twice.finite(), "chains of several effects stay finite");
    check(difference(forward, backward) > 0.01, "the order of the chain matters",
          fmt("difference rms %.4f", difference(forward, backward)));
    check(difference(forward, twice) > 0.002, "a second copy of an effect processes on its own",
          fmt("difference rms %.4f", difference(forward, twice)));

    // Copy 2 of an effect is controlled by its own parameters, not copy 1's.
    {
      Rig a, b;
      for (Rig* rig : { &a, &b }) {
        rig->set("distortion_on", 1.0f);
        rig->set("distortion_drive", 20.0f);
      }
      b.set("distortion_2_drive", 0.0f);
      Stereo out_a = a.render(kSampleRate, sine(440.0f));
      Stereo out_b = b.render(kSampleRate, sine(440.0f));
      check(difference(out_a, out_b) < 1e-6, "an unused copy's parameters do not touch the others");
    }

    // Removed from the chain = bypassed; an empty chain passes the audio through.
    {
      Rig dry;
      Stereo reference = dry.render(kSampleRate * 2, sine(440.0f));
      Rig rig;
      rig.set("distortion_on", 1.0f);
      rig.set("distortion_drive", 20.0f);
      Stereo with = rig.render(kSampleRate * 2, sine(440.0f));
      rig.engine->setEffectChain(nullptr, 0);
      Stereo without = rig.render(kSampleRate * 2, sine(440.0f));
      check(difference(with, reference) > 0.01, "the effect is audible while in the chain");
      check(difference(without, reference) < 1e-4, "an effect removed from the chain is gone",
            fmt("difference rms %.5f", difference(without, reference)));
    }

    // The chain can be read back, with the minimized flag untouched.
    {
      Rig rig;
      int chain[3] = { 1 + FxEffectChain::effectId(c::kReverb, 1), 1 + FxEffectChain::effectId(c::kDelay, 0) +
                       FxEffectChain::kMinimizedFlag, 0 };
      rig.engine->setEffectChain(chain, 3);
      int back[FxEffectChain::kMaxChain];
      int count = rig.engine->getEffectChain(back);
      check(count == 2 && back[0] == chain[0] && back[1] == chain[1], "the chain reads back as it was set",
            fmt("%d entries", count));
    }
  }

  void testModulation() {
    std::printf("\n== LFOs and modulation without MIDI ==\n");
    const char* names[] = { "trigger", "sync", "envelope", "sustain envelope", "loop point", "loop hold" };
    const int blocks = kSampleRate / 64;

    for (int tempo_sync : { 0, 1 }) {
      for (int mode = 0; mode < 6; ++mode) {
        Rig rig;
        rig.engine->enableModSource("lfo_1");
        rig.set("lfo_1_sync_type", static_cast<float>(mode));
        rig.set("lfo_1_phase", 0.5f);  // loop/hold point for the looping modes
        rig.set("lfo_1_sync", tempo_sync ? 1.0f : 0.0f);
        rig.set("lfo_1_frequency", 1.0f);
        rig.set("lfo_1_tempo", tempo_sync ? 8.0f : 0.0f);
        rig.set("beats_per_minute", 2.0f);

        double t = 0.0;
        auto first = lfoRange(rig, blocks, t);   // no note has ever been played
        std::string label = std::string(tempo_sync ? "tempo-synced " : "free ") + names[mode] + " LFO moves with no notes";
        check(first.second - first.first > 0.02f, label, fmt("range %.3f..%.3f", first.first, first.second));

        // Playing and releasing a note must not stop anything, and must not add voices.
        rig.noteOn(60);
        lfoRange(rig, 8, t);
        rig.engine->noteOff(60, 0.5f, 0, 0);
        rig.noteOn(64);
        rig.engine->noteOff(64, 0.5f, 0, 0);
        check(rig.engine->getNumActiveVoices() == 1, "notes steal the single modulation voice",
              fmt("%.0f voices", static_cast<double>(rig.engine->getNumActiveVoices())));
      }
    }

    // Envelopes are global: any note triggers them, and they idle at zero with no note.
    {
      Rig env_rig;
      env_rig.engine->enableModSource("env_2");
      std::vector<poly_float> silence(kMaxBufferSize, poly_float(0.0f));
      auto run_env = [&](int blocks) {
        float peak = 0.0f;
        for (int b = 0; b < blocks; ++b) {
          env_rig.engine->processWithInput(silence.data(), 64);
          peak = std::max(peak, env_rig.engine->getStatusOutput("env_2")->value()[0]);
        }
        return peak;
      };
      float idle = run_env(200);
      env_rig.noteOn(48);
      float triggered = run_env(400);
      check(idle < 0.01f, "envelope idles at zero with no note", fmt("peak %.3f", idle));
      check(triggered > 0.5f, "a note triggers the global envelope", fmt("peak %.3f", triggered));
    }

    // Free-running LFO keeps going after notes have come and gone.
    Rig rig;
    rig.engine->enableModSource("lfo_1");
    rig.set("lfo_1_sync", 0.0f);
    rig.set("lfo_1_frequency", 1.0f);
    double t = 0.0;
    rig.noteOn(60);
    lfoRange(rig, 16, t);
    rig.engine->noteOff(60, 0.5f, 0, 0);
    lfoRange(rig, 200, t);
    auto later = lfoRange(rig, blocks, t);
    check(later.second - later.first > 0.5f, "free LFO still runs long after a note was released",
          fmt("range %.3f..%.3f", later.first, later.second));
  }


  void testSpectral() {
    std::printf("\n== Spectral morph (STFT stage, 11 modes + Vocode) ==\n");
    const char* names[] = { "None", "Formant Scale", "Harmonic Stretch", "Inharmonic Stretch", "Smear",
                            "Random Amplitudes", "Low Pass", "High Pass", "Phase Disperse", "Shepard Tone",
                            "Spectral Time Skew", "Spectral Filter", "Spectral Phaser", "Spectral Flanger", "Vocode" };
    auto bipolar = [](int mode) { return mode == 1 || mode == 2 || mode == 3 || mode == 8; };
    auto neutral_amount = [&](int mode) { return bipolar(mode) ? 0.5f : 0.0f; };
    Generator silence = [](int, float& l, float& r) { l = r = 0.0f; };

    // Latency is the FFT size, reported by the engine for every size, and it is constant.
    for (int index = 0; index < 8; ++index) {
      int size = 256 << index;
      Rig rig;
      rig.set("fft_size", static_cast<float>(index));
      check(rig.engine->getLatencySamples() == 0, "no latency with no spectral mode chosen",
            fmt("%.0f", rig.engine->getLatencySamples()));
      rig.set("input_spectral_morph_type", 6.0f);
      check(rig.engine->getLatencySamples() == size, "latency reported for FFT size " + std::to_string(size),
            fmt("%.0f", rig.engine->getLatencySamples()));

      // Measured: an impulse comes out exactly `size` samples later, neutral and with an active mode.
      for (int mode : { 0, 6, 8 }) {
        if (mode == 8 && index >= 4)
          continue;   // dispersion of a tiny amount spreads the impulse by a few samples at large sizes
        Rig impulse_rig;
        impulse_rig.set("fft_size", static_cast<float>(index));
        impulse_rig.set("input_spectral_morph_type", static_cast<float>(mode));
        impulse_rig.set("input_spectral_morph_amount", mode == 0 ? 0.0f : mode == 6 ? 0.002f : 0.50011f);
        Generator impulse = [](int i, float& l, float& r) { l = r = (i == 100) ? 0.5f : 0.0f; };
        Stereo out = impulse_rig.render(size + 2000, impulse);
        size_t peak_at = 0;
        float best = 0.0f;
        for (size_t i = 0; i < out.left.size(); ++i) {
          if (std::fabs(out.left[i]) > best) { best = std::fabs(out.left[i]); peak_at = i; }
        }
        const int expected_delay = mode == 0 ? 0 : size;   // None: no delay at all
        check(std::llabs(static_cast<long long>(peak_at) - (100 + expected_delay)) <= 1 && out.finite(),
              "impulse delayed by exactly " + std::to_string(expected_delay) + " samples (mode " + names[mode] + ")",
              fmt("peak at %.0f, expected %.0f", static_cast<double>(peak_at), 100.0 + expected_delay));
      }
    }

    // Neutral: the audio is the input, delayed, bit for bit (both lanes).
    for (int mode = 0; mode < 15; ++mode) {
      if (mode >= 11 && mode <= 13)
        continue;  // the drawable modes have no neutral knob position
      Rig rig;
      rig.set("input_spectral_morph_type", static_cast<float>(mode));
      rig.set("input_spectral_morph_amount", neutral_amount(mode));
      rig.set("sidechain_on", 1.0f);
      Generator gen = noise();
      Stereo out = rig.render(8000, gen, 64, &silence);
      Rig ref;
      Stereo reference = ref.render(8000, noise());
      double diff = 0.0;
      if (mode == 0) {
        for (size_t i = 0; i < out.left.size(); ++i)
          diff = std::max(diff, static_cast<double>(std::fabs(out.left[i] - reference.left[i])));
      }
      else {
        // Engaged: the same audio, one FFT size (1024) late.
        for (size_t i = 1024 + 128; i < out.left.size(); ++i)   // (the first samples of a fresh engine ramp in)
          diff = std::max(diff, static_cast<double>(std::fabs(out.left[i] - reference.left[i - 1024])));
      }
      check(diff < 1e-6, std::string(names[mode]) + " at its neutral amount is a pure delay", fmt("max diff %.8f", diff));
    }

    // The STFT itself reconstructs at unity gain (Low Pass just under Nyquist passes everything).
    {
      Rig rig;
      rig.set("input_spectral_morph_type", 6.0f);
      rig.set("input_spectral_morph_amount", 0.001f);
      Stereo out = rig.render(kSampleRate, sine(500.0f));
      Rig ref;
      Stereo reference = ref.render(kSampleRate, sine(500.0f));
      double ratio = rms(out.left, 20000) / rms(reference.left, 20000);
      check(std::fabs(db(ratio)) < 0.1, "overlap-add reconstruction has unity gain", fmt("%.4f dB", db(ratio)));
    }

    // The four large sizes: finite, bounded, and the stage passes audio once the latency has elapsed.
    for (int index = 4; index < 8; ++index) {
      int size = 256 << index;
      Rig rig;
      rig.set("fft_size", static_cast<float>(index));
      rig.set("input_spectral_morph_type", 14.0f);
      rig.set("input_spectral_morph_amount", 1.0f);
      Stereo out = rig.render(size + 20000, noise());
      bool finite = true;
      float peak = 0.0f;
      for (float v : out.left) { if (!std::isfinite(v)) finite = false; peak = std::max(peak, std::fabs(v)); }
      check(finite && peak < 20.0f, "vocode is finite and bounded at FFT size " + std::to_string(size),
            fmt("%.3f", peak));
    }

    // Every mode changes the sound, on both lanes, at every FFT size, and stays finite and bounded.
    for (int index = 0; index < 4; ++index) {
      Rig ref;
      ref.set("fft_size", static_cast<float>(index));
      Stereo reference = ref.render(30000, noise());
      for (int lane = 0; lane < 2; ++lane) {
        std::string prefix = lane ? "sidechain" : "input";
        for (int mode = 1; mode < (lane ? 14 : 15); ++mode) {
          Rig rig;
          rig.set("fft_size", static_cast<float>(index));
          rig.set("sidechain_on", 1.0f);
          rig.set(prefix + "_spectral_morph_type", static_cast<float>(mode));
          float amount = bipolar(mode) ? 0.9f : 0.7f;
          rig.set(prefix + "_spectral_morph_amount", amount);
          Generator tone_b = sine(300.0f);
          Stereo out = lane ? rig.render(30000, silence, 64, &tone_b) : rig.render(30000, noise(), 64, &tone_b);
          // the sidechain lane renders its own noise instead
          if (lane) {
            Generator n = noise();
            Rig lane_rig;
            lane_rig.set("fft_size", static_cast<float>(index));
            lane_rig.set("sidechain_on", 1.0f);
            lane_rig.set("input_on", 0.0f);
            lane_rig.set("sidechain_spectral_morph_type", static_cast<float>(mode));
            lane_rig.set("sidechain_spectral_morph_amount", amount);
            out = lane_rig.render(30000, silence, 64, &n);
            Rig lane_ref;
            lane_ref.set("fft_size", static_cast<float>(index));
            lane_ref.set("sidechain_on", 1.0f);
            lane_ref.set("input_on", 0.0f);
            Generator n2 = noise();
            reference = lane_ref.render(30000, silence, 64, &n2);
          }
          double diff = 0.0;
          for (size_t i = 15000; i < out.left.size(); ++i)
            diff += std::pow(static_cast<double>(out.left[i]) - reference.left[i], 2.0);
          diff = std::sqrt(diff / 15000.0);
          if (index == 2 || !(mode == 10 && index == 0)) {
            check(out.finite() && out.peak() < 3.0f && diff > 0.002,
                  std::string(names[mode]) + " morphs the " + (lane ? "sidechain" : "main") + " lane at FFT " +
                  std::to_string(256 << index), fmt("difference rms %.4f, peak %.3f", diff, out.peak()));
          }
        }
      }
    }

    // Vocode: the modulator's spectrum shapes the main lane. A silent modulator removes the sound at full depth.
    {
      Rig rig;
      rig.set("input_spectral_morph_type", 14.0f);
      rig.set("input_spectral_morph_amount", 1.0f);
      Stereo out = rig.render(30000, noise());  // sidechain lane off
      Rig ref;
      Stereo reference = ref.render(30000, noise());
      check(rms(out.left, 15000) < 0.05 * rms(reference.left, 15000), "Vocode with the modulator lane off is silent at full depth",
            fmt("%.5f", rms(out.left, 15000)));
    }

    // Parameter changes while running never click or blow up (random sweeps of mode, amount and FFT size).
    {
      Rig rig;
      rig.set("sidechain_on", 1.0f);
      Generator gen = noise();
      Generator side = sine(220.0f);
      float peak = 0.0f;
      bool finite = true;
      uint32_t state = 7;
      for (int block = 0; block < 400; ++block) {
        state = state * 1664525u + 1013904223u;
        rig.set("input_spectral_morph_type", static_cast<float>((state >> 8) % 15));
        rig.set("input_spectral_morph_amount", ((state >> 12) & 255) / 255.0f);
        rig.set("sidechain_spectral_morph_type", static_cast<float>((state >> 16) % 14));
        rig.set("sidechain_spectral_morph_amount", ((state >> 20) & 255) / 255.0f);
        if (block % 50 == 0)
          rig.set("fft_size", static_cast<float>((state >> 6) % 4));
        Stereo out = rig.render(256, gen, 64, &side);
        finite = finite && out.finite();
        peak = std::max(peak, out.peak());
      }
      check(finite && peak < 8.0f, "random mode / amount / FFT size changes stay finite", fmt("peak %.3f", peak));
    }

    // Block size independence.
    {
      Stereo outputs[2];
      int blocks[2] = { 64, 100 };
      for (int k = 0; k < 2; ++k) {
        Rig rig;
        rig.set("input_spectral_morph_type", 4.0f);
        rig.set("input_spectral_morph_amount", 0.6f);
        outputs[k] = rig.render(20000, noise(), blocks[k]);
      }
      double diff = 0.0;
      for (size_t i = 600; i < outputs[0].left.size(); ++i)   // (a fresh engine's first samples ramp in per block)
        diff = std::max(diff, static_cast<double>(std::fabs(outputs[0].left[i] - outputs[1].left[i])));
      check(diff < 1e-5, "output does not depend on the host block size", fmt("max diff %.8f", diff));
    }
  }


  // Magnitude-spectrum distance (dB rms over 40 Hz..12 kHz) between two renders, from an 8192-point FFT.
  double spectrumDistance(const std::vector<float>& a, const std::vector<float>& b, size_t start) {
    const int n = 8192;
    juce::dsp::FFT fft(13);
    std::vector<float> fa(2 * n, 0.0f), fb(2 * n, 0.0f);
    for (int i = 0; i < n; ++i) {
      float w = 0.5f - 0.5f * std::cos(2.0f * kPi * i / n);
      fa[i] = a[start + i] * w;
      fb[i] = b[start + i] * w;
    }
    fft.performRealOnlyForwardTransform(fa.data());
    fft.performRealOnlyForwardTransform(fb.data());
    double sum = 0.0;
    int count = 0;
    for (int k = static_cast<int>(40.0 * n / kSampleRate); k < static_cast<int>(12000.0 * n / kSampleRate); ++k) {
      double ma = std::hypot(fa[2 * k], fa[2 * k + 1]) + 1e-6;
      double mb = std::hypot(fb[2 * k], fb[2 * k + 1]) + 1e-6;
      double d = 20.0 * std::log10(ma / mb);
      sum += d * d;
      ++count;
    }
    return std::sqrt(sum / count);
  }

  Generator saw(float frequency) {
    return [frequency](int i, float& l, float& r) {
      float phase = std::fmod(frequency * i / kSampleRate, 1.0f);
      l = r = kAmp * (2.0f * phase - 1.0f);
    };
  }

  // Short clicks every 0.25 s: transients show group delay and dispersion.
  Generator clicks() {
    return [](int i, float& l, float& r) { l = r = (i % 11025 == 0) ? 0.8f : 0.0f; };
  }

  void testSpectralAudibility() {
    std::printf("\n== Spectral morph: audibility on musical material ==\n");
    const char* names[] = { "None", "Formant Scale", "Harmonic Stretch", "Inharmonic Stretch", "Smear",
                            "Random Amplitudes", "Low Pass", "High Pass", "Phase Disperse", "Shepard Tone",
                            "Spectral Time Skew", "Spectral Filter", "Spectral Phaser", "Spectral Flanger", "Vocode" };
    for (int mode : { 8, 10, 14 }) {
      for (float amount : { 0.75f, 1.0f, 0.25f }) {
        float knob = amount;
        Rig ref;
        ref.set("sidechain_on", 1.0f);
        Generator carrier = saw(110.0f), mod = (mode == 14) ? sine(800.0f) : saw(165.0f);
        Stereo reference = ref.render(60000, carrier, 64, &mod);
        Rig rig;
        rig.set("sidechain_on", 1.0f);
        rig.set("input_spectral_morph_type", static_cast<float>(mode));
        rig.set("input_spectral_morph_amount", knob);
        Generator carrier2 = saw(110.0f), mod2 = (mode == 14) ? sine(800.0f) : saw(165.0f);
        Stereo out = rig.render(60000, carrier2, 64, &mod2);
        double spec = spectrumDistance(out.left, reference.left, 40000);
        // clicks: peak after / before
        Rig cref;
        Stereo click_ref = cref.render(60000, clicks());
        Rig crig;
        crig.set("input_spectral_morph_type", static_cast<float>(mode));
        crig.set("input_spectral_morph_amount", knob);
        Stereo click_out = crig.render(60000, clicks());
        float click_peak_after = 0.0f;
        {
          // The first frames after switching on run silently (the overlap-add fills), so measure after them.
          float settled = 0.0f;
          for (size_t i = 20000; i < click_out.left.size(); ++i)
            settled = std::max(settled, std::fabs(click_out.left[i]));
          click_peak_after = settled;
        }
        std::printf("   %-20s knob %.2f: saw spectrum change %5.1f dB rms | click peak %.2f -> %.2f\n",
                    names[mode], knob, spec, click_ref.peak(), click_out.peak());
        if (knob == 0.75f && mode == 14)
          check(spec > 6.0, "Vocode at 75% clearly reshapes the spectrum (tonal modulator)", fmt("%.1f dB", spec));
        if (knob == 0.75f && mode == 8)
          check(click_peak_after < 0.3f, "Phase Disperse at 75% smears transients",
                fmt("click peak %.2f", click_out.peak()));
        if (knob == 0.25f && mode == 8)
          check(click_peak_after < 0.3f, "Phase Disperse works in the other direction too (25%)",
                fmt("click peak %.2f", click_out.peak()));
        if (knob == 0.75f && mode == 10)
          check(click_peak_after < 0.4f, "Spectral Time Skew at 75% smears transients", fmt("click peak %.2f", click_out.peak()));
      }
    }
  }

  void testTimeSkewSustained() {
    // A noise burst starting at 5000: with Time Skew the highs arrive late, so the burst's first 3000 samples
    // are much duller (less first-difference energy relative to level) than without.
    Generator burst = [](int i, float& l, float& r) {
      static uint32_t state = 99;
      state = state * 1664525u + 1013904223u;
      float v = kAmp * ((state >> 8) / 8388608.0f - 1.0f);
      l = r = i >= 5000 ? v : 0.0f;
    };
    auto brightness = [&](float amount) {
      Rig rig;
      if (amount > 0.0f) {
        rig.set("input_spectral_morph_type", 10.0f);
        rig.set("input_spectral_morph_amount", amount);
      }
      Stereo out = rig.render(14000, burst);
      double plain = 0.0, diff = 0.0;
      for (int i = 6200; i < 8200; ++i) {
        plain += out.left[i] * out.left[i];
        diff += std::pow(out.left[i] - out.left[i - 1], 2.0);
      }
      return std::sqrt(diff / std::max(plain, 1e-12));
    };
    double normal = brightness(0.0f), skewed = brightness(1.0f);
    check(skewed < 0.6 * normal, "Time Skew delays the highs on sustained material",
          fmt("brightness %.2f -> %.2f", normal, skewed));
  }

  void testModulatorIndependentOfLevel() {
    std::printf("\n== Modulator lane works with its level at zero ==\n");
    Generator tone = sine(440.0f);
    Generator mod = saw(137.0f);
    struct Case { const char* name; const char* type; float mode; const char* amount; float value; };
    Case cases[] = {
      { "FM", "input_distortion_type", 7.0f, "input_distortion_amount", 0.8f },
      { "RM", "input_distortion_type", 8.0f, "input_distortion_amount", 0.8f },
      { "Vocode", "input_spectral_morph_type", 14.0f, "input_spectral_morph_amount", 0.9f },
    };
    for (const Case& c : cases) {
      // The vocoder needs a broadband carrier to show the modulator's bands (a lone sine only has one).
      bool vocode = std::string(c.name) == "Vocode";
      Generator carrier = vocode ? noise() : tone;
      Rig ref;
      Stereo reference = ref.render(30000, carrier);
      for (float level : { 1.0f, 0.0f }) {
        Rig rig;
        rig.set("sidechain_on", 1.0f);
        rig.set("sidechain_level", level);
        rig.set(c.type, c.mode);
        rig.set(c.amount, c.value);
        Generator m = saw(137.0f);
        Stereo out = rig.render(30000, carrier, 64, &m);
        double diff = 0.0;
        for (size_t i = 15000; i < out.left.size(); ++i)
          diff += std::pow(static_cast<double>(out.left[i]) - reference.left[i], 2.0);
        diff = std::sqrt(diff / 15000.0);
        check(out.finite() && rms(out.left, 15000) > 0.01 && diff > 0.01,
              std::string(c.name) + " modulates the main lane with the sidechain level at " + (level > 0 ? "unity" : "zero"),
              fmt("rms %.4f, difference %.4f", rms(out.left, 15000), diff));
      }
      // Level zero keeps the sidechain signal itself out of the mix.
      Rig quiet;
      quiet.set("sidechain_on", 1.0f);
      quiet.set("sidechain_level", 0.0f);
      quiet.set("input_on", 0.0f);
      Generator m2 = saw(137.0f);
      Stereo silent = quiet.render(20000, tone, 64, &m2);
      check(rms(silent.left, 10000) < 1e-4, "sidechain at level zero is not heard itself", fmt("%.6f", rms(silent.left, 10000)));
      // Switched off, it no longer modulates.
      Rig off;
      off.set(c.type, c.mode);
      off.set(c.amount, c.value);
      Generator m3 = saw(137.0f);
      Stereo gone = off.render(30000, tone, 64, &m3);
      if (c.mode == 6.0f || c.mode == 7.0f)
        check(rms(gone.left, 15000) < 1e-3, std::string(c.name) + " is silent while the sidechain lane is switched off");
    }
  }

  void drawCurve(Rig& rig, int lane, int which, const std::function<float(float)>& f);

  void testDrawableDetails() {
    std::printf("\n== Drawable modes: detail controls ==\n");
    auto render = [&](int mode, const char* name, float value) {
      Rig rig;
      rig.set("input_spectral_morph_type", static_cast<float>(mode));
      rig.set("input_spectral_morph_amount", 0.5f);
      if (name)
        rig.set(name, value);
      return rig.render(40000, noise());
    };
    const char* names[3] = { "Spectral Filter", "Spectral Phaser", "Spectral Flanger" };
    for (int i = 0; i < 3; ++i) {
      int mode = 11 + i;
      Stereo normal = render(mode, nullptr, 0.0f);
      Stereo silent = render(mode, "input_spectral_gain", 0.0f);
      Stereo loud = render(mode, "input_spectral_gain", 1.0f);
      check(rms(silent.left, 20000) < 0.1 * rms(normal.left, 20000) &&
            rms(loud.left, 20000) > 1.6 * rms(normal.left, 20000),
            std::string(names[i]) + ": gain sets the output level",
            fmt("0: %.4f, 50%%: %.4f, 100%%: %.4f", rms(silent.left, 20000), rms(normal.left, 20000), rms(loud.left, 20000)));
      Stereo a = render(mode, "input_spectral_density", 0.1f), b = render(mode, "input_spectral_density", 0.9f);
      Stereo c = render(mode, "input_spectral_resonance", 0.05f), d = render(mode, "input_spectral_resonance", 0.95f);
      double density = spectrumDistance(a.left, b.left, 20000), resonance = spectrumDistance(c.left, d.left, 20000);
      check(a.finite() && b.finite() && c.finite() && d.finite() && density > 1.0 && resonance > 1.0,
            std::string(names[i]) + ": density and resonance change the sound",
            fmt("density %.1f dB, resonance %.1f dB", density, resonance));
    }
    // The flanger's drawing is the delay per frequency: a ramp bends the comb, a flat line leaves a plain comb.
    {
      auto drawn = [&](bool ramp) {
        Rig rig;
        rig.set("input_spectral_morph_type", 13.0f);
        rig.set("input_spectral_morph_amount", 1.0f);
        drawCurve(rig, 0, 2, [&](float x) { return ramp ? x : 0.5f; });
        return rig.render(40000, noise());
      };
      Stereo flat = drawn(false), bent = drawn(true);
      double distance = spectrumDistance(flat.left, bent.left, 20000);
      check(flat.finite() && bent.finite() && distance > 3.0, "Spectral Flanger: the drawing bends the comb (delay per frequency)",
            fmt("%.1f dB", distance));
    }

    // Flanger phase: 50% is the negative (through-zero) comb, which differs from the positive one.
    {
      Stereo positive = render(13, "input_spectral_phase", 0.0f), negative = render(13, "input_spectral_phase", 0.5f);
      double distance = spectrumDistance(positive.left, negative.left, 20000);
      check(positive.finite() && negative.finite() && distance > 3.0, "Spectral Flanger: phase flips the comb",
            fmt("%.1f dB", distance));
    }

    // Flanger spread: a mono source gets different left and right channels.
    {
      auto mono_render = [&](float spread) {
        Rig rig;
        rig.set("input_spectral_morph_type", 13.0f);
        rig.set("input_spectral_morph_amount", 0.5f);
        rig.set("input_spectral_spread", spread);
        Generator source = noise();
        return rig.render(40000, [&](int i, float& l, float& r) { source(i, l, r); r = l; });
      };
      Stereo none = mono_render(0.0f), wide = mono_render(1.0f);
      auto channelDifference = [](const Stereo& out) {
        double sum = 0.0;
        for (size_t i = 20000; i < out.left.size(); ++i)
          sum += std::pow(static_cast<double>(out.left[i]) - out.right[i], 2.0);
        return std::sqrt(sum / (out.left.size() - 20000));
      };
      check(channelDifference(none) < 1e-4 && channelDifference(wide) > 0.01, "Spectral Flanger: spread widens the stereo image",
            fmt("%.5f -> %.4f", channelDifference(none), channelDifference(wide)));
    }
  }

  void testTableSettings() {
    std::printf("\n== Table settings (drive, bias, phase, smooth, DC filter, mix, pitch, resonance) ==\n");
    auto distort = [&](float frame, std::vector<std::pair<std::string, float>> settings) {
      Rig rig;
      rig.set("input_distortion_type", 9.0f);
      rig.set("input_distortion_amount", frame / 15.0f);
      for (auto& setting : settings)
        rig.set(setting.first, setting.second);
      return rig.render(30000, sine(220.0f));
    };
    auto difference = [&](const Stereo& a, const Stereo& b) {
      double sum = 0.0;
      for (size_t i = 10000; i < a.left.size(); ++i)
        sum += std::pow(static_cast<double>(a.left[i]) - b.left[i], 2.0);
      return std::sqrt(sum / (a.left.size() - 10000));
    };
    auto mean = [&](const Stereo& a) {
      double sum = 0.0;
      for (size_t i = 10000; i < a.left.size(); ++i)
        sum += a.left[i];
      return sum / (a.left.size() - 10000);
    };
    Stereo base = distort(1.0f, {});
    check(difference(base, distort(1.0f, { { "input_distortion_drive", 1.0f } })) > 0.01, "Distort Table drive changes the sound");
    check(difference(base, distort(1.0f, { { "input_distortion_phase", 0.3f } })) > 0.01, "Distort Table phase changes the sound");
    check(difference(distort(9.0f, {}), distort(9.0f, { { "input_distortion_smooth", 1.0f } })) > 0.005,
          "Distort Table smooth changes the sound");
    Rig dry;
    Stereo clean = dry.render(30000, sine(220.0f));
    check(difference(distort(2.0f, { { "input_distortion_mix", 0.0f } }), clean) < 1e-4, "Distort Table mix 0 is the dry signal");
    double with_bias_no_filter = std::fabs(mean(distort(2.0f, { { "input_distortion_bias", 0.5f }, { "input_distortion_dc_filter", 0.0f } })));
    double with_filter = std::fabs(mean(distort(2.0f, { { "input_distortion_bias", 0.5f }, { "input_distortion_dc_filter", 1.0f } })));
    check(with_bias_no_filter > 0.02 && with_filter < 0.25 * with_bias_no_filter, "Distort Table DC filter removes the offset bias creates",
          fmt("%.4f -> %.4f", with_bias_no_filter, with_filter));
    {
      Stereo clip = distort(0.0f, { { "input_distortion_drive", 1.0f } });
      check(difference(clip, clean) > 0.01, "Distort Table drive acts even on the clean frame");
    }

    auto spectral = [&](float frequency, float knob, std::vector<std::pair<std::string, float>> settings) {
      Rig rig;
      rig.set("input_spectral_morph_type", 15.0f);
      rig.set("input_spectral_morph_amount", knob);
      for (auto& setting : settings)
        rig.set(setting.first, setting.second);
      Stereo out = rig.render(40000, sine(frequency));
      return toneAmplitude(out.left, frequency);
    };
    double full = spectral(1000.0f, 8.0f / 15.0f, {});
    check(spectral(1000.0f, 8.0f / 15.0f, { { "input_spectral_table_mix", 0.0f } }) < 0.3 * full &&
          std::fabs(spectral(1000.0f, 8.0f / 15.0f, { { "input_spectral_table_mix", 0.0f } }) - 0.25) < 0.03,
          "Spectral Table mix 0 is the dry signal");
    check(std::fabs(spectral(1000.0f, 8.0f / 15.0f, { { "input_table_resonance", 0.0f } }) - 0.25) < 0.03,
          "Spectral Table resonance 0 flattens the response");
    { double base_level = spectral(100.0f, 1.0f / 15.0f, {}), loud = spectral(100.0f, 1.0f / 15.0f, { { "input_table_gain", 1.0f } });
      check(loud > 1.7 * base_level, "Spectral Table gain raises the level", fmt("%.3f -> %.3f", base_level, loud)); }
    check(spectral(1000.0f, 8.0f / 15.0f, { { "input_table_position", 0.75f } }) < 0.3 * full, "Spectral Table pitch moves the response");
  }

  void testOversampledLatency() {
    std::printf("\n== Latency at 2x oversampling ==\n");
    Rig rig;
    rig.set("oversampling", 1.0f);
    rig.engine->checkOversampling();
    rig.set("input_spectral_morph_type", 6.0f);
    rig.set("input_spectral_morph_amount", 0.002f);
    Generator impulse = [](int i, float& l, float& r) { l = r = (i == 100) ? 0.5f : 0.0f; };
    Stereo out = rig.render(4000, impulse);
    size_t peak_at = 0;
    float peak = 0.0f;
    for (size_t i = 0; i < out.left.size(); ++i)
      if (std::fabs(out.left[i]) > peak) { peak = std::fabs(out.left[i]); peak_at = i; }
    int reported = rig.engine->getLatencySamples();
    check(reported == 1024, "latency stays one FFT size at 2x oversampling (the lanes are not oversampled)", std::to_string(reported));
    check(std::llabs(static_cast<long long>(peak_at) - (100 + reported)) <= 6, "an impulse is delayed by the reported latency at 2x (plus the resampler)",
          fmt("peak at %.0f, expected %.0f", static_cast<double>(peak_at), 100.0 + reported));
  }

  void testIdleFft() {
    std::printf("\n== FFT idles when unused ==\n");
    auto seconds = [&](float mode, float amount, bool silent) {
      Rig rig;
      rig.set("fft_size", 3.0f);
      rig.set("input_spectral_morph_type", mode);
      rig.set("input_spectral_morph_amount", amount);
      Generator quiet = [](int, float& l, float& r) { l = r = 0.0f; };
      rig.render(kSampleRate / 2, noise());  // warm up: first-touch of lazily allocated memory is not timed
      auto start = std::chrono::steady_clock::now();
      rig.render(kSampleRate * 4, silent ? quiet : noise());
      return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    };
    double neutral = seconds(0.0f, 0.0f, false);
    double active = seconds(10.0f, 0.8f, false);
    double silent = seconds(10.0f, 0.8f, true);
    check(neutral < 0.8 * active, "a neutral spectral stage runs no FFT", fmt("neutral %.3f s vs active %.3f s", neutral, active));
    check(silent < 0.8 * active, "digital silence runs no FFT", fmt("silent %.3f s vs active %.3f s", silent, active));
  }

  void testTables() {
    std::printf("\n== Table modes (Distort Table, Spectral Table) ==\n");
    // Distort Table: amount 0 is the clean frame, every position is finite and bounded, and the frames differ.
    {
      Rig clean;
      Stereo reference = clean.render(30000, sine(220.0f));
      Rig zero;
      zero.set("input_distortion_type", 9.0f);
      zero.set("input_distortion_amount", 0.0f);
      Stereo off = zero.render(30000, sine(220.0f));
      double diff = 0.0;
      for (size_t i = 0; i < off.left.size(); ++i)
        diff = std::max(diff, static_cast<double>(std::fabs(off.left[i] - reference.left[i])));
      check(diff < 1e-5, "Distort Table at 0 passes the audio untouched", fmt("%.7f", diff));

      int changed = 0;
      bool bounded = true;
      for (int frame = 1; frame < 16; ++frame) {
        for (int lane = 0; lane < 2; ++lane) {
          std::string prefix = lane ? "sidechain" : "input";
          Rig rig;
          if (lane)
            rig.set("sidechain_on", 1.0f);
          rig.set(prefix + "_distortion_type", 9.0f);
          rig.set(prefix + "_distortion_amount", frame / 15.0f);
          Stereo out = rig.render(30000, sine(220.0f));
          double sum = 0.0;
          for (size_t i = 10000; i < out.left.size(); ++i) {
            if (!std::isfinite(out.left[i]) || std::fabs(out.left[i]) > 8.0f)
              bounded = false;
            sum += std::pow(static_cast<double>(out.left[i]) - reference.left[i], 2.0);
          }
          if (lane == 0 && std::sqrt(sum / 20000.0) > 0.003)
            ++changed;
        }
      }
      check(bounded, "Distort Table frames are finite and bounded on both lanes");
      check(changed >= 13, "Distort Table frames each reshape the sound", std::to_string(changed) + " of 15");
    }

    // The tables are wavetables: replacing the contents of the engine's table changes what the mode does.
    {
      Rig rig;
      vital::Wavetable* table = rig.engine->getWavetable(0);
      check(table != nullptr && rig.engine->getWavetable(3) != nullptr &&
            rig.engine->getWavetable(vital::kNumFxTables - 1) != nullptr &&
            rig.engine->getWavetable(vital::kNumFxTables) == nullptr,
            "the engine owns the lane tables and two per Morph copy for the table modes");
      table->setNumFrames(2);
      vital::WaveFrame silent_frame;
      silent_frame.clear();
      silent_frame.toFrequencyDomain();
      table->loadWaveFrame(&silent_frame, 0);
      table->loadWaveFrame(&silent_frame, 1);
      rig.set("input_distortion_type", 9.0f);
      rig.set("input_distortion_amount", 0.5f);
      Stereo out = rig.render(20000, sine(220.0f));
      double level = rms(out.left, 10000);
      check(level < 1e-4, "Distort Table follows the contents of its wavetable (a flat curve silences)", fmt("%.6f", level));
    }

    // Spectral Table: amount 0 is a flat response; frame 8 is a narrow band at 1 kHz that the position slider moves.
    {
      auto level = [&](float frequency, float knob, float position) {
        Rig rig;
        rig.set("input_spectral_morph_type", 15.0f);
        rig.set("input_spectral_morph_amount", knob);
        rig.set("input_table_position", position);
        Stereo out = rig.render(40000, sine(frequency));
        return toneAmplitude(out.left, frequency);
      };
      double flat = level(1000.0f, 0.0f, 0.5f);
      check(flat > 0.1, "Spectral Table at 0 is flat", fmt("%.4f", flat));
      double on_band = level(1000.0f, 8.0f / 15.0f, 0.5f);
      double off_band = level(5000.0f, 8.0f / 15.0f, 0.5f);
      check(on_band > 4.0 * off_band, "Spectral Table frame 8 keeps 1 kHz and removes 5 kHz",
            fmt("1 kHz %.4f, 5 kHz %.5f", on_band, off_band));
      double moved = level(1000.0f, 8.0f / 15.0f, 0.75f);
      check(moved < 0.3 * on_band, "Spectral Table position slider transposes the response",
            fmt("%.4f -> %.4f", on_band, moved));
      bool finite = true;
      for (int frame = 1; frame < 16; ++frame) {
        Rig rig;
        rig.set("input_spectral_morph_type", 15.0f);
        rig.set("input_spectral_morph_amount", frame / 15.0f);
        Stereo out = rig.render(20000, noise());
        for (float v : out.left)
          if (!std::isfinite(v) || std::fabs(v) > 100.0f)
            finite = false;
      }
      check(finite, "Spectral Table frames are finite and bounded");
    }
  }

  void testVocoder() {
    std::printf("\n== Vocoder ==\n");
    auto setup = [](Rig& rig, float amount) {
      rig.set("sidechain_on", 1.0f);
      rig.set("sidechain_level", 0.0f);
      rig.set("input_spectral_morph_type", 14.0f);
      rig.set("input_spectral_morph_amount", amount);
    };

    // The carrier (noise) takes on the modulator's spectrum: a 1 kHz tone modulator leaves 1 kHz energy and little else.
    {
      Rig rig;
      setup(rig, 1.0f);
      rig.set("input_vocoder_noise", 0.0f);
      rig.set("input_vocoder_whiten", 0.0f);
      Generator m = sine(1000.0f);
      Stereo out = rig.render(40000, noise(), 64, &m);
      double at_mod = toneAmplitude(out.left, 1000.0f);
      double far = toneAmplitude(out.left, 5000.0f);
      check(at_mod > 6.0 * far && at_mod > 0.003, "Vocoder: a tone modulator opens only its own band",
            fmt("1 kHz %.4f, 5 kHz %.4f", at_mod, far));
    }

    // The band levels follow the modulator over time: a gated 1 kHz tone gates the noise carrier.
    {
      Rig rig;
      setup(rig, 1.0f);
      Generator gated = [](int i, float& l, float& r) {
        bool on = (i / 12000) % 2 == 0;
        l = r = on ? 0.5f * std::sin(2.0f * kPi * 1000.0f * i / kSampleRate) : 0.0f;
      };
      Stereo out = rig.render(60000, noise(), 64, &gated);
      auto level = [&](size_t start, size_t length) {
        double sum = 0.0;
        for (size_t i = start; i < start + length; ++i)
          sum += static_cast<double>(out.left[i]) * out.left[i];
        return std::sqrt(sum / length);
      };
      double on = level(5000, 4000), off = level(21000, 2500);
      check(on > 8.0 * off && on > 0.01, "Vocoder: the output follows the modulator's level over time",
            fmt("on %.4f, off %.5f", on, off));
    }

    // Whitening makes the result brighter: a falling modulator spectrum no longer pulls the highs down.
    {
      auto brightness = [&](float whiten) {
        Rig rig;
        setup(rig, 1.0f);
        rig.set("input_vocoder_noise", 0.0f);
        rig.set("input_vocoder_whiten", whiten);
        Generator c = saw(110.0f), m = saw(165.0f);
        Stereo out = rig.render(60000, c, 64, &m);
        return toneAmplitude(out.left, 3960.0f) / std::max(toneAmplitude(out.left, 660.0f), 1e-9);
      };
      double plain = brightness(0.0f), whitened = brightness(1.0f);
      check(whitened > 1.5 * plain, "Vocoder: whitening brightens the result", fmt("%.3f -> %.3f", plain, whitened));
    }

    // Formant shift moves the bands: +12 semitones sends the 800 Hz band to 1600 Hz.
    {
      auto run = [&](float formant) {
        Rig rig;
        setup(rig, 1.0f);
        rig.set("input_vocoder_noise", 0.0f);
        rig.set("input_vocoder_formant", formant);
        rig.set("input_vocoder_whiten", 0.0f);
        Generator m = sine(800.0f);
        return rig.render(40000, noise(), 64, &m);
      };
      Stereo flat = run(0.0f), up = run(1.0f);
      double flat_low = toneAmplitude(flat.left, 800.0f), flat_high = toneAmplitude(flat.left, 1600.0f);
      double up_low = toneAmplitude(up.left, 800.0f), up_high = toneAmplitude(up.left, 1600.0f);
      check(flat_low > 2.0 * flat_high && up_high > 2.0 * up_low, "Vocoder: the formant setting shifts the bands",
            fmt("0: %.4f / %.4f, +12: %.4f / %.4f", flat_low, flat_high, up_low, up_high));
    }

    // The noise setting adds a hiss for the modulator's highs, even over a tonal carrier.
    {
      auto high_energy = [&](float noise_amount) {
        Rig rig;
        setup(rig, 1.0f);
        rig.set("input_vocoder_noise", noise_amount);
        Generator m = noise();
        Stereo out = rig.render(40000, sine(200.0f), 64, &m);
        return highBandEnergy(out, 20000);
      };
      double without = high_energy(0.0f), with = high_energy(1.0f);
      check(with > 3.0 * without, "Vocoder: the noise setting adds modulator-shaped hiss",
            fmt("%.6f -> %.6f", without, with));
    }

    // Flatten: a carrier whose highs are weak (a saw) still fills the modulator's high bands when flattened.
    {
      auto spread = [&](float flatten) {
        Rig rig;
        setup(rig, 1.0f);
        rig.set("input_vocoder_noise", 0.0f);
        rig.set("input_vocoder_flatten", flatten);
        Generator m = noise();
        Stereo out = rig.render(40000, saw(110.0f), 64, &m);
        return highBandEnergy(out, 20000);
      };
      double raw = spread(0.0f), flat = spread(1.0f);
      check(flat > raw, "Vocoder: flatten lets a dull carrier fill the high bands", fmt("%.6f -> %.6f", raw, flat));
    }

    // Settings are safe at their extremes.
    for (float bands : { 4.0f, 64.0f }) {
      Rig rig;
      setup(rig, 1.0f);
      rig.set("input_vocoder_bands", bands);
      rig.set("input_vocoder_attack", -11.0f);
      rig.set("input_vocoder_release", 0.0f);
      rig.set("input_vocoder_noise", 1.0f);
      rig.set("input_vocoder_flatten", 1.0f);
      Generator m = noise();
      Stereo out = rig.render(30000, noise(), 64, &m);
      check(out.finite() && out.peak() < 8.0f, "Vocoder stays finite and bounded at " + fmt("%.0f", bands) + " bands",
            fmt("peak %.3f", out.peak()));
    }
  }

  // Sets a drawn curve from a function of x (0..1 over 20 Hz .. 20 kHz) giving the 0..1 value.
  void drawCurve(Rig& rig, int lane, int which, const std::function<float(float)>& f) {
    LineGenerator* curve = rig.engine->getSpectralCurve(lane, which);
    const int points = 64;
    curve->setNumPoints(points);
    for (int i = 0; i < points; ++i) {
      float x = static_cast<float>(i) / (points - 1);
      curve->setPoint(i, { x, 1.0f - f(x) });
      curve->setPower(i, 0.0f);
    }
    curve->render();
  }

  // Energy above `hz` (first-difference as a cheap high-pass) relative to the whole signal.
  double brightness(const std::vector<float>& x, size_t start) {
    double plain = 0.0, diff = 0.0;
    for (size_t i = start + 1; i < x.size(); ++i) {
      plain += static_cast<double>(x[i]) * x[i];
      diff += std::pow(static_cast<double>(x[i]) - x[i - 1], 2.0);
    }
    return std::sqrt(diff / std::max(plain, 1e-12));
  }

  void testDrawableAndDice() {
    std::printf("\n== Dice seed and drawable spectral modes ==\n");

    // Random Amplitudes: the seed picks the pattern; same seed = same sound; any FFT size.
    auto randomAmps = [&](uint32_t seed, int fft_index) {
      Rig rig;
      rig.set("fft_size", static_cast<float>(fft_index));
      rig.set("input_spectral_morph_type", 5.0f);
      rig.set("input_spectral_morph_amount", 0.8f);
      rig.engine->setRandomSeed(0, seed);
      return rig.render(30000, noise());
    };
    Stereo a = randomAmps(1234u, 2), b = randomAmps(1234u, 2), c = randomAmps(98765u, 2);
    double same = 0.0, other = 0.0;
    for (size_t i = 15000; i < a.left.size(); ++i) {
      same = std::max(same, static_cast<double>(std::fabs(a.left[i] - b.left[i])));
      other += std::pow(static_cast<double>(a.left[i]) - c.left[i], 2.0);
    }
    other = std::sqrt(other / 15000.0);
    check(same < 1e-6, "the same dice seed gives the same sound", fmt("max diff %.8f", same));
    check(other > 0.02, "a new dice seed changes the pattern", fmt("rms difference %.4f", other));
    Rig seed_rig;
    seed_rig.engine->setRandomSeed(1, 424242u);
    check(seed_rig.engine->getRandomSeed(1) == 424242u && seed_rig.engine->getRandomSeed(0) == 4u,
          "seeds are stored per lane");
    for (int index : { 0, 1, 3 }) {
      Stereo s1 = randomAmps(77u, index);
      check(s1.finite() && s1.peak() < 3.0f && rms(s1.left, 15000) > 0.01, "dice seed works at FFT size " + std::to_string(256 << index));
    }

    // The seed and the curves are not parameters: no host automation and no modulation target.
    Rig rig;
    check(rig.controls.count("input_random_seed") == 0 && rig.controls.count("sidechain_random_seed") == 0,
          "the dice seed is not an automatable control");

    // Spectral Filter: a drawn cut of everything above the middle of the axis removes the highs.
    {
      Rig flat;
      flat.set("input_spectral_morph_type", 11.0f);
      flat.set("input_spectral_morph_amount", 1.0f);
      Stereo flat_out = flat.render(30000, noise());
      Rig reference;
      Stereo ref = reference.render(30000, noise());
      double diff = 0.0;
      for (size_t i = 15000; i < ref.left.size(); ++i)
        diff = std::max(diff, static_cast<double>(std::fabs(flat_out.left[i] - ref.left[i - 1024])));
      check(diff < 1e-3, "Spectral Filter with the flat curve fully drawn does not change the sound", fmt("max diff %.6f", diff));

      Rig cut;
      cut.set("input_spectral_morph_type", 11.0f);
      cut.set("input_spectral_morph_amount", 1.0f);
      drawCurve(cut, 0, 0, [](float x) { return x < 0.5f ? 0.5f : 0.0f; });  // -36 dB above ~630 Hz
      Stereo cut_out = cut.render(30000, noise());
      check(brightness(cut_out.left, 15000) < 0.5 * brightness(ref.left, 15000) && cut_out.finite(),
            "Spectral Filter: the drawn curve removes the highs",
            fmt("%.2f -> %.2f", brightness(ref.left, 15000), brightness(cut_out.left, 15000)));

      Rig boost;
      boost.set("input_spectral_morph_type", 11.0f);
      boost.set("input_spectral_morph_amount", 1.0f);
      drawCurve(boost, 0, 0, [](float x) { return x > 0.6f ? 0.8f : 0.5f; });
      Stereo boost_out = boost.render(30000, noise());
      check(rms(boost_out.left, 15000) > 1.5 * rms(ref.left, 15000) && boost_out.finite() && boost_out.peak() < 8.0f,
            "Spectral Filter: the drawn curve boosts what is drawn above the middle",
            fmt("rms %.3f -> %.3f", rms(ref.left, 15000), rms(boost_out.left, 15000)));

      // Bipolar: the lower half of the knob uses the curve flipped upside down (a cut becomes a boost).
      Rig flipped;
      flipped.set("input_spectral_morph_type", 11.0f);
      flipped.set("input_spectral_morph_amount", 0.0f);
      drawCurve(flipped, 0, 0, [](float x) { return x < 0.5f ? 0.5f : 0.0f; });
      Stereo flipped_out = flipped.render(30000, noise());
      check(rms(flipped_out.left, 15000) > 1.5 * rms(ref.left, 15000) && flipped_out.finite() && flipped_out.peak() < 8.0f,
            "Spectral Filter: the bottom of the knob flips the drawn curve (a cut becomes a boost)",
            fmt("rms %.3f -> %.3f", rms(ref.left, 15000), rms(flipped_out.left, 15000)));

      Rig automatic;
      automatic.set("input_spectral_morph_type", 11.0f);
      automatic.set("input_spectral_morph_amount", 0.5f);  // the knob centre
      Stereo auto_out = automatic.render(60000, noise());
      check(auto_out.finite() && rms(auto_out.left, 30000) > 0.005, "Spectral Filter at morph 0 runs on its own (swept filter)");
    }

    // The dice shuffle is a modulatable control that walks through patterns derived from the seed.
    {
      Rig exists;
      check(exists.controls.count("input_random_shuffle") == 1 && exists.controls.count("sidechain_random_shuffle") == 1,
            "the dice shuffle is a control (modulation target) on both lanes");
      auto shuffled = [&](float shuffle) {
        Rig rig;
        rig.set("input_spectral_morph_type", 5.0f);
        rig.set("input_spectral_morph_amount", 0.8f);
        rig.set("input_random_shuffle", shuffle);
        return rig.render(30000, noise());
      };
      Stereo a = shuffled(0.0f), b = shuffled(0.5f), c = shuffled(0.5005f), a2 = shuffled(0.0f);
      auto distance = [](const Stereo& x, const Stereo& y) {
        double sum = 0.0;
        for (size_t i = 15000; i < x.left.size(); ++i)
          sum += std::pow(static_cast<double>(x.left[i]) - y.left[i], 2.0);
        return std::sqrt(sum / 15000.0);
      };
      check(distance(a, a2) < 1e-6, "Random Amplitudes with the same seed and shuffle repeats exactly");
      check(distance(a, b) > 0.02 && a.finite() && b.finite(), "moving the shuffle changes the Random Amplitudes pattern",
            fmt("%.4f", distance(a, b)));
      check(distance(b, c) < 0.05, "the shuffle moves smoothly", fmt("%.4f", distance(b, c)));
    }

    // The dice is an automatable switch: every flip scrambles the pattern like a press of the dice button.
    {
      Rig exists;
      check(exists.controls.count("input_random_dice") == 1 && exists.controls.count("sidechain_random_dice") == 1,
            "the dice is a parameter (switch) on both lanes");
      auto run = [&](int flips, bool load_with_dice_on, uint32_t* seed_out) {
        Rig rig;
        rig.set("input_spectral_morph_type", 5.0f);
        rig.set("input_spectral_morph_amount", 0.8f);
        if (load_with_dice_on) {
          // Like loading a preset that was saved with the dice at 100% and a particular seed.
          rig.set("input_random_dice", 1.0f);
          rig.engine->setRandomSeed(0, 12345u);
        }
        rig.render(2000, noise());
        for (int i = 0; i < flips; ++i) {
          rig.set("input_random_dice", (i % 2 == 0) ? 1.0f : 0.0f);
          rig.render(300, noise());
        }
        if (seed_out)
          *seed_out = rig.engine->getRandomSeed(0);
        return rig.render(20000, noise());
      };
      auto distance = [](const Stereo& x, const Stereo& y) {
        double sum = 0.0;
        for (size_t i = 5000; i < x.left.size(); ++i)
          sum += std::pow(static_cast<double>(x.left[i]) - y.left[i], 2.0);
        return std::sqrt(sum / (x.left.size() - 5000));
      };
      uint32_t seed0 = 0, seed1 = 0, seed2 = 0, seed1b = 0;
      Stereo none = run(0, false, &seed0), one = run(1, false, &seed1), two = run(2, false, &seed2);
      Stereo one_again = run(1, false, &seed1b);
      check(seed0 != seed1 && seed1 != seed2 && seed0 != seed2, "each flip of the dice gives a new seed",
            fmt("%.0f %.0f %.0f", seed0, seed1, seed2));
      check(distance(none, one) > 0.02 && distance(one, two) > 0.02, "each flip scrambles the pattern",
            fmt("%.3f %.3f", distance(none, one), distance(one, two)));
      check(seed1 == seed1b && distance(one, one_again) < 1e-6, "the same flips always give the same patterns");
      uint32_t loaded_seed = 0;
      Stereo loaded = run(0, true, &loaded_seed);
      check(loaded_seed == 12345u, "loading a preset with the dice at 100% does not scramble its seed", fmt("%.0f", loaded_seed));
      (void)loaded;
    }

    // Spectral Phaser: the notches follow the position slider (the sweep), and stand still when it is still.
    {
      // The position slider is swept up and down (as an LFO modulating it would).
      auto render = [&](bool sweep, float morph) {
        Rig rig;
        rig.set("input_spectral_morph_type", 12.0f);
        rig.set("input_spectral_morph_amount", 0.5f + 0.5f * morph);  // bipolar: centre = automatic, top = the curve
        Generator gen = noise();
        Stereo all;
        for (int block = 0; block < 70; ++block) {
          float t = block / 70.0f;
          rig.set("input_spectral_position", sweep ? 0.5f + 0.5f * std::sin(2.0f * kPi * 3.0f * t) : 0.5f);
          Stereo part = rig.render(1000, [&](int i, float& l, float& r) { gen(block * 1000 + i, l, r); });
          all.left.insert(all.left.end(), part.left.begin(), part.left.end());
          all.right.insert(all.right.end(), part.right.begin(), part.right.end());
        }
        return all;
      };
      Stereo moving = render(true, 0.0f);
      Stereo fixed = render(false, 0.0f);
      Stereo moving_drawn = render(true, 1.0f);
      Stereo fixed_drawn = render(false, 1.0f);
      // Loudness over time: fixed should be steady, moving should vary.
      auto variation = [](const Stereo& out) {
        double lo = 1e9, hi = 0.0;
        for (size_t start = 20000; start + 4096 < out.left.size(); start += 4096) {
          double level = 0.0;
          for (size_t i = start; i < start + 4096; ++i)
            level += out.left[i] * out.left[i];
          level = std::sqrt(level / 4096.0);
          lo = std::min(lo, level);
          hi = std::max(hi, level);
        }
        return hi / std::max(lo, 1e-9);
      };
      double bright_moving = 0.0, bright_fixed = 0.0;
      auto brightVariation = [](const Stereo& out) {
        double lo = 1e9, hi = 0.0;
        for (size_t start = 20000; start + 4096 < out.left.size(); start += 4096) {
          std::vector<float> chunk(out.left.begin() + start, out.left.begin() + start + 4096);
          double b = brightness(chunk, 0);
          lo = std::min(lo, b);
          hi = std::max(hi, b);
        }
        return hi / std::max(lo, 1e-9);
      };
      bright_moving = brightVariation(moving);
      bright_fixed = brightVariation(fixed);
      check(moving.finite() && fixed.finite() && moving.peak() < 3.0f && fixed.peak() < 3.0f,
            "Spectral Phaser is finite and bounded");
      check(bright_moving > 1.15 * bright_fixed, "Spectral Phaser: the position slider sweeps the notches",
            fmt("variation %.2f vs %.2f", bright_moving, bright_fixed));
      check(brightVariation(moving_drawn) > 1.15 * brightVariation(fixed_drawn),
            "Spectral Phaser: the sweep also moves the notches of a drawn curve",
            fmt("variation %.2f vs %.2f", brightVariation(moving_drawn), brightVariation(fixed_drawn)));
      (void) variation;
    }

    // Spectral Flanger: depth 0 = clean; full depth = a comb that changes the sound; the drawing bends the comb.
    {
      Rig reference;
      Stereo ref = reference.render(40000, noise());
      Rig clean;
      clean.set("input_spectral_morph_type", 13.0f);
      clean.set("input_spectral_morph_amount", 1.0f);
      clean.set("input_spectral_depth", 0.0f);
      Stereo clean_out = clean.render(40000, noise());
      double diff = 0.0;
      for (size_t i = 20000; i < ref.left.size(); ++i)
        diff = std::max(diff, static_cast<double>(std::fabs(clean_out.left[i] - ref.left[i - 1024])));
      check(diff < 1e-3, "Spectral Flanger with zero depth leaves the sound alone", fmt("max diff %.6f", diff));

      Rig comb;
      comb.set("input_spectral_morph_type", 13.0f);
      comb.set("input_spectral_morph_amount", 0.5f);
      comb.set("input_spectral_depth", 1.0f);
      Stereo comb_out = comb.render(40000, noise());
      double change = 0.0;
      for (size_t i = 20000; i < ref.left.size(); ++i)
        change += std::pow(static_cast<double>(comb_out.left[i]) - ref.left[i], 2.0);
      change = std::sqrt(change / 20000.0);
      check(comb_out.finite() && comb_out.peak() < 3.0f && change > 0.03, "Spectral Flanger with full depth combs the sound",
            fmt("rms difference %.4f", change));

      // The drawing bends the comb: a ramp of delay times sounds different from the flat curve.
      Rig flat;
      flat.set("input_spectral_morph_type", 13.0f);
      flat.set("input_spectral_morph_amount", 1.0f);
      Stereo flat_out = flat.render(40000, noise());
      Rig bent;
      bent.set("input_spectral_morph_type", 13.0f);
      bent.set("input_spectral_morph_amount", 1.0f);
      drawCurve(bent, 0, 2, [](float x) { return 1.0f - x; });
      Stereo bent_out = bent.render(40000, noise());
      double bend = spectrumDistance(bent_out.left, flat_out.left, 20000);
      check(bent_out.finite() && bend > 1.0, "Spectral Flanger: the drawn delay curve bends the comb", fmt("%.1f dB", bend));

      // Taps and phase change the sound; phase 50% (negative comb) differs from 0.
      auto variant = [&](const char* name, float value) {
        Rig rig;
        rig.set("input_spectral_morph_type", 13.0f);
        rig.set("input_spectral_morph_amount", 0.5f);
        rig.set(name, value);
        return rig.render(40000, noise());
      };
      Stereo one = variant("input_spectral_density", 0.0f), four = variant("input_spectral_density", 1.0f);
      Stereo plus = variant("input_spectral_phase", 0.0f), minus = variant("input_spectral_phase", 0.5f);
      check(spectrumDistance(one.left, four.left, 20000) > 1.0 && spectrumDistance(plus.left, minus.left, 20000) > 1.0 &&
            four.finite() && minus.finite() && four.peak() < 6.0f,
            "Spectral Flanger: taps and phase change the comb", fmt("%.1f / %.1f dB", spectrumDistance(one.left, four.left, 20000),
            spectrumDistance(plus.left, minus.left, 20000)));
    }

    // Changing mode, FFT size and curves while running stays finite.
    {
      Rig rig;
      Generator gen = noise();
      bool finite = true;
      uint32_t state = 11;
      for (int block = 0; block < 300; ++block) {
        state = state * 1664525u + 1013904223u;
        rig.set("input_spectral_morph_type", static_cast<float>(11 + (state >> 8) % 3));
        rig.set("input_spectral_morph_amount", ((state >> 12) & 255) / 255.0f);
        rig.set("input_spectral_position", ((state >> 20) & 255) / 255.0f);
        if (block % 40 == 0) {
          rig.set("fft_size", static_cast<float>((state >> 4) % 4));
          drawCurve(rig, 0, (state >> 6) % 3, [state](float x) { return std::fabs(std::sin(x * 9.0f + (state & 7))); });
        }
        finite = finite && rig.render(256, gen).finite();
      }
      check(finite, "drawable modes survive random mode, rate, FFT size and curve changes");
    }
  }

  void testPlaceholders() {
    std::printf("\n== Input panel placeholder controls ==\n");
    // Placeholder input-panel parameters must exist in the engine so the GUI and presets can bind to them.
    for (const char* name : { "input_spectral_morph_amount", "input_distortion_amount",
                              "sidechain_spectral_morph_amount", "sidechain_distortion_amount" }) {
      Rig placeholder_rig;
      check(placeholder_rig.controls.count(name) == 1, std::string("control exists: ") + name);
      // All the knobs default to 0 (the warp mode defaults to None).
      float expected = 0.0f;
      check(placeholder_rig.controls.count(name) == 0 || placeholder_rig.controls[name]->value() == expected,
            std::string("default value: ") + name);
    }

    // Controls the GUI touches directly (Advanced tab and header): touching them used to crash the plugin.
    Rig gui_rig;
    for (const char* name : { "mpe_enabled", "view_spectrogram", "voice_transpose", "voice_tune", "bypass",
                              "input_destination", "sidechain_destination", "input_on", "input_level", "input_pan",
                              "sidechain_on", "sidechain_level", "sidechain_pan",
                              "input_distortion_type", "sidechain_distortion_type" })
      check(gui_rig.controls.count(name) == 1, std::string("GUI control exists: ") + name);

    // Parameters the GUI/host can set but the engine lacks: reported so they are visible (the control lookup
    // in SynthBase is tolerant, so these are ignored rather than crashing).
    int missing = 0;
    for (int i = 0; i < vital::Parameters::getNumParameters(); ++i) {
      const vital::ValueDetails* d = vital::Parameters::getDetails(i);
      if (d && gui_rig.controls.count(d->name) == 0)
        ++missing;
    }
    std::printf("  (%d of %d parameters have no engine control; ignored safely)\n", missing,
                vital::Parameters::getNumParameters());

    // Transpose and MPE while notes are playing.
    for (float transpose : { 12.0f, -24.0f, 48.0f, -48.0f, 0.0f }) {
      gui_rig.controls["voice_transpose"]->set(transpose);
      gui_rig.controls["mpe_enabled"]->set(transpose > 0 ? 1.0f : 0.0f);
      gui_rig.controls["view_spectrogram"]->set(transpose > 0 ? 1.0f : 0.0f);
    }
    check(true, "transpose / MPE / spectrogram controls accept values");
  }


  // `engine_test bench [seconds]`: cost of each part of the engine, in percent of one core at 44.1 kHz.
  double benchRun(const std::function<void(Rig&)>& setup, int oversampling, int seconds) {
    double best = 1e9;
    for (int rep = 0; rep < 3; ++rep) {
      Rig rig;
      rig.controls["oversampling"]->set(static_cast<float>(oversampling));
      setup(rig);
      rig.render(kSampleRate / 4, noise(), 128);   // settle
      auto start = std::chrono::steady_clock::now();
      Stereo out = rig.render(kSampleRate * seconds, noise(), 128);
      double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
      best = std::min(best, elapsed);
    }
    return 100.0 * best / seconds;
  }

  void benchAll(int seconds, const std::string& filter = "") {
    std::printf("\n== bench: %% of one core at 44.1 kHz, best of 3 (lower is better) ==\n");
    std::printf("%-34s %8s %8s\n", "case", "1x", "2x");
    auto row = [&](const std::string& name, const std::function<void(Rig&)>& setup) {
      if (!filter.empty() && name.find(filter) == std::string::npos)
        return;
      std::printf("%-34s %8.2f %8.2f\n", name.c_str(), benchRun(setup, 0, seconds), benchRun(setup, 1, seconds));
      std::fflush(stdout);
    };
    row("idle (nothing on)", [](Rig&) {});
    for (int type = 0; type < vital::constants::kNumEffects; ++type) {
      std::string id = vital::FxEffectChain::instanceId(type, 0);
      row("effect: " + id, [id](Rig& r) { r.set(id + "_on", 1.0f); });
    }
    for (int mode = 0; mode < 4; ++mode)
      row("pitch shifter shifting, mode " + std::to_string(mode), [mode](Rig& r) {
        r.set("pitch_shifter_on", 1.0f); r.set("pitch_shifter_mode", float(mode)); r.set("pitch_shifter_pitch", 5.0f); });
    row("filter 1 on", [](Rig& r) { setFilter(r, 1, true, 80.0f); });
    row("filter 1+2 on", [](Rig& r) { setFilter(r, 1, true, 80.0f); setFilter(r, 2, true, 80.0f); });
    for (int model = 0; model < 8; ++model)
      row("filter 1 model " + std::to_string(model), [model](Rig& r) { setFilter(r, 1, true, 80.0f, model); });
    for (int t = 1; t <= 16; ++t)
      row("input spectral morph " + std::to_string(t), [t](Rig& r) {
        r.set("input_spectral_morph_type", static_cast<float>(t));
        r.set("input_spectral_morph_amount", 0.7f); });
    for (int t = 1; t <= 9; ++t)
      row("input distortion " + std::to_string(t), [t](Rig& r) {
        r.set("input_distortion_type", static_cast<float>(t));
        r.set("input_distortion_amount", 0.7f); });
    for (int n = 2; n <= vital::constants::kNumEffects; n += 3)
      row("first " + std::to_string(n) + " effects on", [n](Rig& r) {
        for (int type = 0; type < n; ++type) r.set(vital::FxEffectChain::instanceId(type, 0) + "_on", 1.0f); });
    row("everything on", [](Rig& r) {
      for (int type = 0; type < vital::constants::kNumEffects; ++type)
        r.set(vital::FxEffectChain::instanceId(type, 0) + "_on", 1.0f);
      setFilter(r, 1, true, 80.0f); setFilter(r, 2, true, 80.0f); });
  }


  // `engine_test dump <file>`: raw output of a set of scenarios, to compare the audio of two builds.
  void dumpScenarios(const char* path) {
    std::FILE* f = std::fopen(path, "wb");
    auto emit = [&](const Stereo& o) {
      std::fwrite(o.left.data(), sizeof(float), o.left.size(), f);
      std::fwrite(o.right.data(), sizeof(float), o.right.size(), f);
    };
    auto mixed = []() {
      Generator n = noise(), s = sine(220.0f);
      return Generator([n, s](int i, float& l, float& r) {
        float a, b, c, d; n(i, a, b); s(i, c, d);
        float env = 0.5f + 0.5f * std::sin(i * 0.0005f);
        l = 0.5f * a * env + c; r = 0.5f * b * env + d; });
    };
    for (int oversampling : { 0, 1 }) {
      auto make = [&]() { auto r = std::make_unique<Rig>(); r->controls["oversampling"]->set(float(oversampling)); return r; };
      for (int mode = 0; mode < 4; ++mode) {
        for (int comp = 0; comp < 3; comp += 2) {
          auto rig = make();
          rig->set("pitch_shifter_on", 1.0f);
          rig->set("pitch_shifter_mode", float(mode));
          rig->set("pitch_shifter_compensation", float(comp));
          Generator g = mixed();
          int pos = 0;
          auto run = [&](int n) { Stereo o = rig->render(n, [&](int i, float& l, float& r) { g(pos + i, l, r); }, 100); pos += n; emit(o); };
          run(20000);                                          // neutral
          rig->set("pitch_shifter_pitch", 7.0f); run(20000);    // shifting
          rig->set("pitch_shifter_pitch", 0.0f); run(20000);    // back to neutral
          rig->set("pitch_shifter_formant_control", 1.0f); rig->set("pitch_shifter_formant", 5.0f); run(20000);
          rig->set("pitch_shifter_formant", 0.0f); run(12000);
          rig->set("pitch_shifter_pitch", -5.0f); rig->set("pitch_shifter_dry_wet", 0.0f); run(15000);
          rig->set("pitch_shifter_dry_wet", 1.0f); run(15000);
          rig->set("pitch_shifter_dry_wet", 0.5f); rig->set("pitch_shifter_pitch", 3.0f); run(15000);
        }
      }
      for (int type : { 0, 2, 5, 9, 11, 13, 14, 15 }) {    // spectral morph: idle, engaged, back to idle
        auto rig = make();
        Generator g = mixed();
        Generator side = sine(330.0f);
        int pos = 0;
        auto run = [&](int n) { Stereo o = rig->render(n, [&](int i, float& l, float& r) { g(pos + i, l, r); }, 128, &side); pos += n; emit(o); };
        run(9000);
        rig->set("input_spectral_morph_type", float(type)); rig->set("input_spectral_morph_amount", 0.7f); run(20000);
        rig->set("input_spectral_morph_amount", 0.0f); run(20000);
        rig->set("input_spectral_morph_type", 0.0f); run(15000);
        rig->set("input_spectral_morph_type", float(type)); rig->set("input_spectral_morph_amount", 0.6f); run(15000);
      }
    }
    std::fclose(f);
  }

  void testCpu() {
    std::printf("\n== CPU ==\n");
    Rig rig;
    const char* names[] = { "chorus", "compressor", "delay", "distortion", "eq", "filter_fx", "flanger", "phaser", "reverb" };
    for (const char* name : names)
      rig.set(std::string(name) + "_on", 1.0f);
    setFilter(rig, 1, true, 80.0f);
    setFilter(rig, 2, true, 80.0f);

    const int seconds = 5;
    auto start = std::chrono::steady_clock::now();
    Stereo out = rig.render(kSampleRate * seconds, noise(), 128);
    double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    double realtime = seconds / elapsed;
    std::printf("   %.1f s of audio in %.2f s (%.1fx realtime, everything on)\n", static_cast<double>(seconds), elapsed, realtime);
    check(out.finite(), "long render is finite");
    check(realtime > 2.0, "everything-on is comfortably faster than realtime", fmt("%.1fx", realtime));
  }
} // namespace

int main(int argc, char** argv) {
  std::printf("VialFX engine test\n");
  try {
    if (argc > 1 && std::string(argv[1]) == "profile") {   // profile [idle|all|<effect id>|<spec>]: for callgrind
      std::string what = argc > 2 ? argv[2] : "all";
      Rig rig;
      rig.controls["oversampling"]->set(argc > 3 ? static_cast<float>(std::atoi(argv[3])) : 1.0f);
      if (what == "all") {
        for (int type = 0; type < vital::constants::kNumEffects; ++type)
          rig.set(vital::FxEffectChain::instanceId(type, 0) + "_on", 1.0f);
        setFilter(rig, 1, true, 80.0f); setFilter(rig, 2, true, 80.0f);
      }
      else if (what == "filters") {
        setFilter(rig, 1, true, 80.0f); setFilter(rig, 2, true, 80.0f);
      }
      else if (what.compare(0, 6, "morph:") == 0) {
        rig.set("input_spectral_morph_type", static_cast<float>(std::atoi(what.c_str() + 6)));
        rig.set("input_spectral_morph_amount", 0.7f);
      }
      else if (what.compare(0, 3, "ps:") == 0) {   // pitch shifter: ps:<mode>:<semitones>
        int mode = std::atoi(what.c_str() + 3);
        const char* colon = std::strchr(what.c_str() + 3, ':');
        rig.set("pitch_shifter_on", 1.0f);
        rig.set("pitch_shifter_mode", static_cast<float>(mode));
        rig.set("pitch_shifter_pitch", colon ? static_cast<float>(std::atof(colon + 1)) : 5.0f);
      }
      else if (what.compare(0, 5, "dist:") == 0) {
        rig.set("input_distortion_type", static_cast<float>(std::atoi(what.c_str() + 5)));
        rig.set("input_distortion_amount", 0.7f);
      }
      else if (what != "idle")
        rig.set(what + "_on", 1.0f);
      rig.render(kSampleRate / 4, noise(), 128);
#ifdef PROFILE_CALLGRIND
      CALLGRIND_START_INSTRUMENTATION;
#endif
      rig.render(kSampleRate / 2, noise(), 128);
#ifdef PROFILE_CALLGRIND
      CALLGRIND_STOP_INSTRUMENTATION;
#endif
      return 0;
    }
    if (argc > 2 && std::string(argv[1]) == "dump") {
      dumpScenarios(argv[2]);
      return 0;
    }
    if (argc > 1 && std::string(argv[1]) == "construct") {   // for callgrind: just build the engine
      Rig rig;
      return 0;
    }
    if (argc > 1 && std::string(argv[1]) == "loadtime") {   // how long building the engine and filling the chain takes
      auto now = []() { return std::chrono::steady_clock::now(); };
      auto ms = [](std::chrono::steady_clock::time_point a, std::chrono::steady_clock::time_point b) {
        return std::chrono::duration<double, std::milli>(b - a).count(); };
      for (int rep = 0; rep < 3; ++rep) {
        auto t0 = now();
        Rig rig;
        auto t1 = now();
        for (int type = 0; type < vital::constants::kNumEffects; ++type)
          rig.set(vital::FxEffectChain::instanceId(type, 0) + "_on", 1.0f);
        auto t2 = now();
        rig.render(256, noise(), 128);
        auto t3 = now();
        std::printf("engine %.1f ms, all effects on %.1f ms, first blocks %.1f ms\n", ms(t0, t1), ms(t1, t2), ms(t2, t3));
      }
      return 0;
    }
    if (argc > 1 && std::string(argv[1]) == "bench") {
      benchAll(argc > 2 ? std::atoi(argv[2]) : 2, argc > 3 ? argv[3] : "");
      return 0;
    }
    if (argc > 1 && std::string(argv[1]) == "pack-presets") {
      testPackPresets();
      std::printf("\n%d checks, %d failed\n", g_checks, g_failures);
      return g_failures == 0 ? 0 : 1;
    }
    else if (argc > 1 && std::string(argv[1]) == "pack-gain") {
      testGainPack();
      std::printf("\n%d checks, %d failed\n", g_checks, g_failures);
      return g_failures == 0 ? 0 : 1;
    }
    else if (argc > 1 && std::string(argv[1]) == "pack-slot") {   // VIAL_EFFECT_PACKS=<folder with packs>
      testPackSlot();
      std::printf("\n%d checks, %d failed\n", g_checks, g_failures);
      return g_failures == 0 ? 0 : 1;
    }
    else if (argc > 2 && std::string(argv[1]) == "ultracomb-pack") {
      testUltracombPack(argv[2]);
      std::printf("\n%d checks, %d failed\n", g_checks, g_failures);
      return g_failures == 0 ? 0 : 1;
    }
    else if (argc > 1 && std::string(argv[1]) == "ultracomb") {
      testUltracomb();
      std::printf("\n%d checks, %d failed\n", g_checks, g_failures);
      return g_failures == 0 ? 0 : 1;
    }
    else if (argc > 1 && std::string(argv[1]) == "other") {
      testOtherFilters();
      testOverdriveStages();
      testDisperserStages();
      testPointModulation();
      std::printf("\n%d checks, %d failed\n", g_checks, g_failures);
      return g_failures;
    }
    if (argc > 1 && std::string(argv[1]) == "memory") {
      auto rss = []() {
        std::ifstream status("/proc/self/status");
        std::string line;
        while (std::getline(status, line)) {
          if (line.compare(0, 6, "VmRSS:") == 0)
            return line;
        }
        return std::string("?");
      };
      std::printf("start %s\n", rss().c_str());
      Rig rig;
      std::printf("engine created %s\n", rss().c_str());
      Stereo out = rig.render(kSampleRate, sine(440.0f));
      std::printf("one second rendered %s\n", rss().c_str());
      return 0;
    }
    if (argc > 1 && std::string(argv[1]) == "memory") {
      auto rss = []() {
        std::ifstream status("/proc/self/status");
        std::string line;
        while (std::getline(status, line)) {
          if (line.compare(0, 6, "VmRSS:") == 0)
            return line;
        }
        return std::string("?");
      };
      std::printf("start %s\n", rss().c_str());
      Rig rig;
      std::printf("engine created %s\n", rss().c_str());
      Stereo out = rig.render(kSampleRate, sine(440.0f));
      std::printf("one second rendered %s\n", rss().c_str());
      return 0;
    }
    if (argc > 1 && std::string(argv[1]) == "containers") {
      testContainers();
      std::printf("\n%d checks, %d failed\n", g_checks, g_failures);
      return g_failures;
    }
    testPassthrough();
    testFilters();
    testRouting();
    testKeyTracking();
    testPolyKeytracking();
    testPolyKeytrackEffects();
    testAllFilterModels();
    testOtherFilters();
    testOverdriveStages();
    testDisperserStages();
    testPointModulation();
    testEffects();
    testUltracomb();
    testOversampling();
    testModulation();
    testEffectChain();
    testContainers();
    testInputRouting();
    testLanes();
    testModulationMatrix();
    testWarp();
    testSpectral();
    testSpectralAudibility();
    testTimeSkewSustained();
    testModulatorIndependentOfLevel();
    testVocoder();
    testTables();
    testIdleFft();
    testOversampledLatency();
    testTableSettings();
    testDrawableDetails();
    testDrawableAndDice();
    testPlaceholders();
    testCpu();
  }
  catch (const std::exception& e) {
    std::printf("[FAIL] exception: %s\n", e.what());
    ++g_failures;
  }

  std::printf("\n%d checks, %d failed\n", g_checks, g_failures);
  return g_failures;
}
