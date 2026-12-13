// VialFX - Ultracomb module. Licensed under GPL-3.0-or-later.
#include "ultracomb_module.h"

#include "ultracomb.h"

namespace vital {

  UltracombModule::UltracombModule() : SynthModule(0, 1), ultracomb_(nullptr) { }

  UltracombModule::~UltracombModule() { }

  void UltracombModule::init() {
    ultracomb_ = new Ultracomb();
    ultracomb_->useOutput(output());
    addIdleProcessor(ultracomb_);

    ultracomb_->plug(createMonoModControl("ultracomb_strength"), Ultracomb::kStrength);
    ultracomb_->plug(createMonoModControl("ultracomb_phasing"), Ultracomb::kPhasing);
    ultracomb_->plug(createMonoModControl("ultracomb_flanging"), Ultracomb::kFlanging);
    ultracomb_->plug(createMonoModControl("ultracomb_chaos"), Ultracomb::kChaos);
    ultracomb_->plug(createMonoModControl("ultracomb_speed"), Ultracomb::kSpeed);
    ultracomb_->plug(createMonoModControl("ultracomb_multiplier"), Ultracomb::kMultiplier);
    ultracomb_->plug(createMonoModControl("ultracomb_low_cut"), Ultracomb::kLowCut);
    ultracomb_->plug(createMonoModControl("ultracomb_high_cut"), Ultracomb::kHighCut);

    SynthModule::init();
  }

  void UltracombModule::hardReset() {
    ultracomb_->hardReset();
  }

  void UltracombModule::enable(bool enable) {
    SynthModule::enable(enable);
    process(1);
    if (!enable)
      ultracomb_->hardReset();
  }

  void UltracombModule::setSampleRate(int sample_rate) {
    SynthModule::setSampleRate(sample_rate);
    ultracomb_->setSampleRate(sample_rate);
  }

  void UltracombModule::processWithInput(const poly_float* audio_in, int num_samples) {
    SynthModule::process(num_samples);
    ultracomb_->processWithInput(audio_in, num_samples);
  }
} // namespace vital
