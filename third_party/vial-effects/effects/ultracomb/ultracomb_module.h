// VialFX - Ultracomb module. Licensed under GPL-3.0-or-later.
#pragma once

#include "synth_constants.h"
#include "synth_module.h"

namespace vital {
  class Ultracomb;

  class UltracombModule : public SynthModule {
    public:
      UltracombModule();
      virtual ~UltracombModule();

      void init() override;
      void hardReset() override;
      void enable(bool enable) override;
      void setSampleRate(int sample_rate) override;
      void processWithInput(const poly_float* audio_in, int num_samples) override;

      Processor* clone() const override { return new UltracombModule(*this); }

    protected:
      Ultracomb* ultracomb_;

      JUCE_LEAK_DETECTOR(UltracombModule)
  };
} // namespace vital
