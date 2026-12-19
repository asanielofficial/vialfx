// VialFX - generic effect slot that runs a loadable effect pack. Licensed under GPL-3.0-or-later.
#pragma once

#include "synth_constants.h"
#include "synth_module.h"
#include "../../loader/pack_registry.h"

#include <atomic>
#include <vector>

namespace vital {
  // Takes the 16 parameter controls as inputs and does nothing: plugging a control into a processor of the module is what
  // makes the module's control chain (mono router, scaling) run every block.
  class PackControlSink : public Processor {
    public:
      PackControlSink() : Processor(vial_packs::kMaxPackParams, 0) { }
      void process(int) override { }
      Processor* clone() const override { return nullptr; }
  };

  // One of the pool of generic effects. Which pack it runs is decided by vial_packs::Registry (slot -> pack); the
  // parameters packfx<k>_p0.. take the pack's parameters in the order of its effect.json.
  class PackModule : public SynthModule {
    public:
      explicit PackModule(int slot);
      virtual ~PackModule();

      void init() override;
      void hardReset() override;
      void enable(bool enable) override;
      void setSampleRate(int sample_rate) override;
      void processWithInput(const poly_float* audio_in, int num_samples) override;

      // Creates the pack's instance if its library has been loaded since. Not for the audio thread.
      void bind();
      bool isBound() const { return instance_.load() != nullptr; }

      // A pack instance cannot be copied; effects are never cloned.
      Processor* clone() const override { return nullptr; }

    protected:
      void destroyInstance();

      int slot_;
      int sample_rate_ = kDefaultSampleRate;
      PackControlSink* sink_ = nullptr;
      // The last value given to the pack per parameter (the flag, not NaN: the host builds with -ffast-math).
      float sent_[vial_packs::kMaxPackParams] = {};
      bool has_sent_[vial_packs::kMaxPackParams] = {};
      std::atomic<void*> instance_{nullptr};
      const VialEffectApi* api_ = nullptr;
      int num_params_ = 0;
      std::vector<float> left_, right_, out_left_, out_right_;

      JUCE_LEAK_DETECTOR(PackModule)
  };
} // namespace vital
