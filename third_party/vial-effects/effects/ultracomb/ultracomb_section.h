// VialFX - Ultracomb section. Licensed under GPL-3.0-or-later.
#pragma once

#include "JuceHeader.h"
#include "synth_section.h"

class SynthButton;
class SynthSlider;
class UltracombViewer;

class UltracombSection : public SynthSection {
  public:
    UltracombSection(String name, const std::string& id);
    virtual ~UltracombSection();

    void paintBackground(Graphics& g) override;
    void paintBackgroundShadow(Graphics& g) override { if (isActive()) paintTabShadow(g); }
    void resized() override;
    void setActive(bool active) override;

    // The icon of the effect in the effects list, in a 1x1 box.
    static Path icon();

  private:
    std::unique_ptr<SynthButton> on_;
    std::unique_ptr<SynthSlider> flanging_, chaos_, phasing_, speed_, multiplier_, strength_, low_cut_, high_cut_;
    std::unique_ptr<UltracombViewer> viewer_;
    std::string id_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(UltracombSection)
};
