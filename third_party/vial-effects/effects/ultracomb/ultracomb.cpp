// VialFX - Ultracomb effect. Licensed under GPL-3.0-or-later.
#include "ultracomb.h"

#include <algorithm>
#include <cmath>

namespace vital {

  namespace {
    constexpr float kUcPi = 3.14159265358979f;
    constexpr float kUcButterworthQ = 0.70710678f;
    constexpr float kUcShiftFadeSeconds = 0.05f;
    constexpr float kUcPowerWindowSeconds = 0.3f;     // gain compensation measures over about 300 ms: it levels, it does not pump
    constexpr float kUcMaxDelayRate = 0.25f;        // samples of delay change per sample while gliding
    constexpr float kUcJumpSeconds = 0.0015f;       // a delay change bigger than this crossfades
    constexpr float kUcFadeSeconds = 0.025f;
    constexpr int kUcHilbertQuality = 1;              // 12 poles
  }

  void Ultracomb::Biquad::setLowpass(float frequency, float sample_rate) {
    float w0 = 2.0f * kUcPi * frequency / sample_rate;
    float cosw = std::cos(w0), alpha = std::sin(w0) / (2.0f * kUcButterworthQ);
    float a0 = 1.0f + alpha;
    b0 = (1.0f - cosw) * 0.5f / a0;
    b1 = (1.0f - cosw) / a0;
    b2 = b0;
    a1 = -2.0f * cosw / a0;
    a2 = (1.0f - alpha) / a0;
  }

  void Ultracomb::Biquad::setHighpass(float frequency, float sample_rate) {
    float w0 = 2.0f * kUcPi * frequency / sample_rate;
    float cosw = std::cos(w0), alpha = std::sin(w0) / (2.0f * kUcButterworthQ);
    float a0 = 1.0f + alpha;
    b0 = (1.0f + cosw) * 0.5f / a0;
    b1 = -(1.0f + cosw) / a0;
    b2 = b0;
    a1 = -2.0f * cosw / a0;
    a2 = (1.0f - alpha) / a0;
  }

  void Ultracomb::Biquad::setAllpass(float frequency, float q, float sample_rate) {
    float w0 = 2.0f * kUcPi * frequency / sample_rate;
    float cosw = std::cos(w0), alpha = std::sin(w0) / (2.0f * q);
    float a0 = 1.0f + alpha;
    b0 = (1.0f - alpha) / a0;
    b1 = -2.0f * cosw / a0;
    b2 = 1.0f;
    a1 = b1;
    a2 = b0;
  }

  void Ultracomb::Crossover::split(float x, float& low, float& mid, float& high) {
    low = low_b.tick(low_a.tick(x));
    float upper = high_b.tick(high_a.tick(x));
    mid = mid_low_b.tick(mid_low_a.tick(upper));
    high = mid_high_b.tick(mid_high_a.tick(upper));
  }

  void Ultracomb::Crossover::reset() {
    for (Biquad* b : { &low_a, &low_b, &high_a, &high_b, &mid_low_a, &mid_low_b, &mid_high_a, &mid_high_b })
      b->reset();
  }

  float Ultracomb::Stage::tick(float x, float wet_delay, float dry_delay, const DelayParams& delay_params,
                               float shift_amount, float cosine, float sine) {
    float w = wet.tick(x, wet_delay, delay_params);
    for (Biquad& a : allpass)
      w = a.tick(w);
    if (shift_amount > 0.0f) {
      float re, im;
      hilbert.tick(w, re, im);
      float shifted = re * cosine - im * sine;
      w += (shifted - w) * shift_amount;
    }
    return 0.5f * (dry.tick(x, dry_delay, delay_params) + w);
  }

  void Ultracomb::Stage::clear() {
    wet.clear();
    dry.clear();
    for (Biquad& a : allpass)
      a.reset();
    hilbert.reset();
  }

  Ultracomb::Ultracomb() : Processor(kNumInputs, kNumOutputs) {
    for (bool& active : stage_active_)
      active = false;
    allocate(getSampleRate() > 0 ? getSampleRate() : 44100);
  }

  void Ultracomb::allocate(int sample_rate) {
    if (sample_rate == allocated_rate_)
      return;
    allocated_rate_ = sample_rate;
    const int length = static_cast<int>(std::ceil(kMaxDelaySeconds * sample_rate)) + 8;
    for (Channel& channel : channels_) {
      channel.stages.assign(kMaxStages, Stage());
      for (Stage& stage : channel.stages) {
        stage.wet.resize(length);
        stage.dry.resize(length);
        stage.hilbert.setQuality(kUcHilbertQuality);
      }
    }
    for (bool& active : stage_active_)
      active = false;
    first_block_ = true;
  }

  void Ultracomb::setSampleRate(int sample_rate) {
    Processor::setSampleRate(sample_rate);
    allocate(sample_rate);
    hardReset();   // a new prepare starts from silence
  }

  void Ultracomb::hardReset() {
    for (Channel& channel : channels_) {
      channel.crossover.reset();
      for (Stage& stage : channel.stages)
        stage.clear();
      channel.pre_power = channel.post_power = channel.post_fast = 0.0f;
      channel.dc_x = channel.dc_y = 0.0f;
      channel.gain = 1.0f;
    }
    for (bool& active : stage_active_)
      active = false;
    phase_ = 0.0;
    shift_fade_ = 0.0f;
    first_block_ = true;
  }

  void Ultracomb::phasingToAllpass(float phasing, float sample_rate, float& frequency, float& q) {
    // Continuous piecewise-linear map from the one Phasing control to the all-pass centre frequency and Q.
    const float p = std::min(std::max(phasing, 0.0f), 1.0f) * 100.0f;
    const float max_frequency = std::max(sample_rate * 0.5f - 1000.0f, 12000.0f);
    if (p < 10.0f)
      frequency = max_frequency - ((max_frequency - 10000.0f) / 10.0f) * p;
    else if (p < 30.0f)
      frequency = 10000.0f - (p - 10.0f) * 250.0f;
    else if (p < 80.0f)
      frequency = 5000.0f - (p - 30.0f) * 70.0f;
    else
      frequency = 1500.0f - (p - 80.0f) * 25.0f;

    if (p < 10.0f)
      q = 100.0f - 9.5f * p;
    else if (p < 50.0f)
      q = 5.0f - (p - 10.0f) * 0.075f;
    else if (p < 70.0f)
      q = 2.0f - (p - 50.0f) * 0.05f;
    else
      q = 1.0f - (p - 70.0f) * 0.02f;
  }

  void Ultracomb::process(int num_samples) {
    processWithInput(input(kAudio)->source->buffer, num_samples);
  }

  void Ultracomb::processWithInput(const poly_float* audio_in, int num_samples) {
    poly_float* audio_out = output(kAudioOut)->buffer;
    const float sample_rate = static_cast<float>(getSampleRate());
    const float two_pi = 2.0f * kUcPi;

    auto clampf = [](float v, float lo, float hi) { return std::min(std::max(v, lo), hi); };
    const float target_strength = clampf(input(kStrength)->at(0)[0], 0.0f, 1.0f);
    const float target_phasing = clampf(input(kPhasing)->at(0)[0], 0.0f, 1.0f);
    const float wet_seconds = clampf(input(kFlanging)->at(0)[0], 0.0f, 1.0f) * kMaxDelaySeconds;
    const float dry_seconds = clampf(input(kChaos)->at(0)[0], 0.0f, 1.0f) * kMaxDelaySeconds;
    const float target_shift = clampf(input(kSpeed)->at(0)[0], -30.0f, 30.0f);
    const float target_multiplier = clampf(input(kMultiplier)->at(0)[0], 1.0f, static_cast<float>(kMaxStages));
    const float target_low = clampf(input(kLowCut)->at(0)[0], 30.0f, 0.45f * sample_rate);
    const float target_high = clampf(std::max(input(kHighCut)->at(0)[0], target_low), 30.0f, 0.45f * sample_rate);

    // Block-rate controls: filters are re-tuned once per block, from smoothed values.
    const float block_smooth = 1.0f - std::exp(-static_cast<float>(num_samples) / (0.02f * sample_rate));
    if (first_block_) {
      phasing_ = target_phasing;
      low_cut_ = target_low;
      high_cut_ = target_high;
      strength_ = target_strength;
      multiplier_ = target_multiplier;
      first_block_ = false;
    }
    phasing_ += (target_phasing - phasing_) * block_smooth;
    low_cut_ *= std::pow(target_low / low_cut_, block_smooth);
    high_cut_ *= std::pow(target_high / high_cut_, block_smooth);
    const float low = clampf(low_cut_, 30.0f, 0.45f * sample_rate);
    const float high = clampf(std::max(high_cut_, low), 30.0f, 0.45f * sample_rate);

    float ap_frequency, ap_q;
    phasingToAllpass(phasing_, sample_rate, ap_frequency, ap_q);
    ap_frequency = clampf(ap_frequency, 20.0f, 0.49f * sample_rate);
    for (Channel& channel : channels_) {
      Crossover& x = channel.crossover;
      // The set functions only write coefficients, so the filter states keep ringing across a retune.
      x.low_a.setLowpass(low, sample_rate);         x.low_b.setLowpass(low, sample_rate);
      x.high_a.setHighpass(low, sample_rate);       x.high_b.setHighpass(low, sample_rate);
      x.mid_low_a.setLowpass(high, sample_rate);    x.mid_low_b.setLowpass(high, sample_rate);
      x.mid_high_a.setHighpass(high, sample_rate);  x.mid_high_b.setHighpass(high, sample_rate);
      for (Stage& stage : channel.stages)
        for (Biquad& a : stage.allpass)
          a.setAllpass(ap_frequency, ap_q, sample_rate);
    }

    const float sample_smooth = 1.0f - std::exp(-1.0f / (0.02f * sample_rate));
    const float fade_step = 1.0f / (kUcShiftFadeSeconds * sample_rate);
    const float power_smooth = 1.0f - std::exp(-1.0f / (kUcPowerWindowSeconds * sample_rate));
    const float gain_up = 1.0f - std::exp(-1.0f / (0.25f * sample_rate));
    const float gain_down = 1.0f - std::exp(-1.0f / (0.004f * sample_rate));
    const float fast_smooth = 1.0f - std::exp(-1.0f / (0.012f * sample_rate));
    const float kUcDcCoef = 1.0f - 2.0f * kUcPi * 8.0f / sample_rate;   // DC blocker corner at 8 Hz
    const bool shift_on = std::fabs(target_shift) > 1.0e-3f;
    DelayParams delay_params;
    delay_params.glide = sample_smooth;
    delay_params.max_rate = kUcMaxDelayRate;
    delay_params.jump = kUcJumpSeconds * sample_rate;
    delay_params.fade_step = 1.0f / (kUcFadeSeconds * sample_rate);

    for (int i = 0; i < num_samples; ++i) {
      shift_ += (target_shift - shift_) * sample_smooth;
      strength_ += (target_strength - strength_) * sample_smooth;
      multiplier_ += (target_multiplier - multiplier_) * sample_smooth;
      shift_fade_ = std::min(std::max(shift_fade_ + (shift_on ? fade_step : -fade_step), 0.0f), 1.0f);

      phase_ += static_cast<double>(two_pi) * shift_ / sample_rate;
      if (phase_ > two_pi) phase_ -= two_pi;
      if (phase_ < -two_pi) phase_ += two_pi;
      const float cosine = static_cast<float>(std::cos(phase_)), sine = static_cast<float>(std::sin(phase_));

      const int full = static_cast<int>(multiplier_);
      const float fraction = multiplier_ - static_cast<float>(full);
      const int used = std::min(full + (fraction > 1.0e-4f ? 1 : 0), static_cast<int>(kMaxStages));
      if (i == 0) {
        for (int s = 0; s < kMaxStages; ++s) {
          bool active = s < used;
          if (stage_active_[s] && !active)
            for (Channel& channel : channels_)
              channel.stages[s].clear();
          stage_active_[s] = active;
        }
      }

      float result[2];
      for (int c = 0; c < 2; ++c) {
        Channel& channel = channels_[c];
        float lo, mid, hi;
        channel.crossover.split(audio_in[i][c], lo, mid, hi);

        float wet = mid;
        for (int s = 0; s < used; ++s) {
          const float wet_delay = stageDelay(wet_seconds, s) * sample_rate;
          const float dry_delay = stageDelay(dry_seconds, s) * sample_rate;
          float out = channel.stages[s].tick(wet, wet_delay, dry_delay, delay_params, shift_fade_, cosine, sine);
          wet = (s < full) ? out : wet + (out - wet) * fraction;
        }

        // DC blocker on the processed band: shifting low notes down (or several shifted stages in a row) can land
        // content at 0 Hz, which would otherwise be sent on as a constant offset.
        {
          float y = wet - channel.dc_x + kUcDcCoef * channel.dc_y;
          channel.dc_x = wet;
          channel.dc_y = y;
          wet = y;
        }

        // Automatic gain compensation: the processed band is brought back to the level of the band that went in.
        // The level is measured slowly (so beating does not make it pump), but a rise in the processed level is seen
        // at once, and the gain comes down fast and goes up slowly, so a signal that returns after a silent stretch of
        // delay does not come back boosted.
        channel.pre_power += (mid * mid - channel.pre_power) * power_smooth;
        channel.post_power += (wet * wet - channel.post_power) * power_smooth;
        channel.post_fast += (wet * wet - channel.post_fast) * fast_smooth;
        // (the fast reading only counts when it is clearly above the slow one, so ripple does not bias the gain)
        float post_measure = channel.post_fast > 1.5f * channel.post_power ? channel.post_fast : channel.post_power;
        float target_gain = std::sqrt((channel.pre_power + 1.0e-9f) / (post_measure + 1.0e-9f));
        target_gain = clampf(target_gain, 0.25f, 2.0f);   // at most +6 dB, so spread-out echoes are not boosted
        channel.gain += (target_gain - channel.gain) * (target_gain < channel.gain ? gain_down : gain_up);
        wet *= channel.gain;

        result[c] = mid + (wet - mid) * strength_ + lo + hi;
      }
      if (!std::isfinite(result[0] + result[1]) || std::fabs(result[0]) > 1.0e4f || std::fabs(result[1]) > 1.0e4f) {
        // Something blew up (an unstable filter state): start over from silence rather than latching on.
        hardReset();
        result[0] = result[1] = 0.0f;
      }
      audio_out[i] = poly_float(result[0], result[1], 0.0f, 0.0f);
    }
  }
} // namespace vital
