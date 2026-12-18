// Ultracomb as a loadable effect pack (format 1). Wraps vital::Ultracomb, the DSP the hosts have built in, behind the
// C interface of vial_effect.h. Licensed under GPL-3.0-or-later.
#include "vial_effect.h"

#include "ultracomb.h"
#include "value.h"
#include "futils.h"

#include <algorithm>
#include <memory>
#include <vector>

namespace {
  using namespace vital;

  // Order of "params" in effect.json. The host-owned "on" switch is not part of it.
  enum Param { kStrength, kPhasing, kFlanging, kChaos, kSpeed, kMultiplier, kLowCut, kHighCut, kNumParams };
  constexpr float kLowCutMin = 4.906891f, kLowCutMax = 14.425215f;   // log2 of 30 Hz and about 21.6 kHz

  // The scaling the hosts apply to these controls (quartic for the delay times, 2^x for the cut frequencies).
  float scaled(int index, float v) {
    switch (index) {
      case kFlanging:
      case kChaos: {
        v = std::max(v, 0.0f);
        v *= v;
        return v * v;
      }
      case kLowCut:
      case kHighCut: return futils::pow(2.0f, std::min(std::max(v, kLowCutMin), kLowCutMax));
      default: return v;
    }
  }

  const int kInputOf[kNumParams] = { Ultracomb::kStrength, Ultracomb::kPhasing, Ultracomb::kFlanging, Ultracomb::kChaos,
                                     Ultracomb::kSpeed, Ultracomb::kMultiplier, Ultracomb::kLowCut, Ultracomb::kHighCut };
  const float kDefaults[kNumParams] = { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, kLowCutMin, kLowCutMax };

  struct Instance {
    Ultracomb ultracomb;
    Value values[kNumParams];
    std::vector<poly_float> input;

    explicit Instance(double sample_rate) {
      input.resize(kMaxBufferSize);
      ultracomb.setSampleRate(static_cast<int>(sample_rate));
      for (int i = 0; i < kNumParams; ++i) {
        ultracomb.plug(&values[i], kInputOf[i]);
        values[i].set(scaled(i, kDefaults[i]));
      }
    }
  };

  VialEffectInstance create(double sample_rate, int, int channels, const VialEffectHost*) {
    if (channels != 2)
      return nullptr;
    return new Instance(sample_rate);
  }

  void destroy(VialEffectInstance i) { delete static_cast<Instance*>(i); }
  void reset(VialEffectInstance i) { static_cast<Instance*>(i)->ultracomb.hardReset(); }

  void setParam(VialEffectInstance i, int index, float value) {
    if (index >= 0 && index < kNumParams)
      static_cast<Instance*>(i)->values[index].set(scaled(index, value));
  }

  void process(VialEffectInstance handle, const float* const* in, float* const* out, int frames) {
    Instance* self = static_cast<Instance*>(handle);
    int done = 0;
    while (done < frames) {
      const int n = std::min(frames - done, static_cast<int>(kMaxBufferSize));
      for (int i = 0; i < n; ++i)
        self->input[i] = poly_float(in[0][done + i], in[1][done + i]);
      for (int p = 0; p < kNumParams; ++p)
        self->values[p].process(1);
      self->ultracomb.processWithInput(self->input.data(), n);
      const mono_float* result = reinterpret_cast<const mono_float*>(self->ultracomb.output(Ultracomb::kAudioOut)->buffer);
      for (int i = 0; i < n; ++i) {
        out[0][done + i] = result[poly_float::kSize * i];
        out[1][done + i] = result[poly_float::kSize * i + 1];
      }
      done += n;
    }
  }

  int latency(VialEffectInstance) { return 0; }
  int tail(VialEffectInstance i) {
    // The longest delay line (kMaxDelaySeconds) plus the stacked stages can ring on; report a conservative second count.
    return static_cast<int>(3.0f * 48000.0f);
  }

  const VialEffectApi kApi = { sizeof(VialEffectApi), VIAL_EFFECT_API_VERSION, create, destroy, reset, setParam, process,
                               latency, tail, nullptr, nullptr };
}

extern "C" VIAL_EFFECT_EXPORT const VialEffectApi* vial_effect_entry(uint32_t host_api_version) {
  return host_api_version >= VIAL_EFFECT_API_VERSION ? &kApi : nullptr;
}
