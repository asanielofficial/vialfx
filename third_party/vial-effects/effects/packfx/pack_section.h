// VialFX - panel of a generic pack effect slot, generated from the pack's parameters. Licensed under GPL-3.0-or-later.
#pragma once

#include "JuceHeader.h"
#include "synth_section.h"

class SynthButton;
class SynthSlider;

class PackSection : public SynthSection {
  public:
    // `id` is "packfx<k>": the slot decides which pack the panel shows.
    PackSection(String name, const std::string& id);
    virtual ~PackSection();

    void paintBackground(Graphics& g) override;
    void paintBackgroundShadow(Graphics& g) override { if (isActive()) paintTabShadow(g); }
    void resized() override;
    void setActive(bool active) override;
    void setAllValues(vital::control_map& controls) override;

    static Path icon();

  private:
    static constexpr int kMaxKnobs = 16;
    int numParams() const;

    std::unique_ptr<SynthButton> on_;
    std::unique_ptr<SynthSlider> knobs_[kMaxKnobs];
    std::string id_;
    int slot_ = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PackSection)
};
