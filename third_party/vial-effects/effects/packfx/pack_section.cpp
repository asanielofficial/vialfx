// VialFX - panel of a generic pack effect slot, generated from the pack's parameters. Licensed under GPL-3.0-or-later.
#include "pack_section.h"

#include "../../loader/pack_registry.h"
#include "skin.h"
#include "synth_button.h"
#include "synth_slider.h"

#include <cmath>

namespace {
  constexpr float kPackW = 580.0f, kPackH = 136.5f;   // section size at the window size of the single-row effects
  constexpr int kColumns = 8;

  const vial_packs::Pack* packOf(int slot) { return vial_packs::Registry::get().slot(slot); }
}

PackSection::PackSection(String name, const std::string& id) : SynthSection(name), id_(id) {
  slot_ = std::atoi(id.c_str() + std::string("packfx").size());
  for (int i = 0; i < kMaxKnobs; ++i) {
    knobs_[i] = std::make_unique<SynthSlider>(id_ + "_p" + std::to_string(i));
    addSlider(knobs_[i].get());
    knobs_[i]->setSliderStyle(Slider::RotaryHorizontalVerticalDrag);
  }
  on_ = std::make_unique<SynthButton>(id_ + "_on");
  addButton(on_.get());
  setActivator(on_.get());
  // The colours of the section come from the skin group of this slot ("Pack1".., see effect.json).
  setSkinOverride(static_cast<Skin::SectionOverride>(Skin::kPack1 + slot_));
}

PackSection::~PackSection() { }

int PackSection::numParams() const {
  const vial_packs::Pack* pack = packOf(slot_);
  return pack ? static_cast<int>(pack->params.size()) : 0;
}

void PackSection::paintBackground(Graphics& g) {
  SynthSection::paintBackground(g);
  setLabelFont(g);

  const vial_packs::Pack* pack = packOf(slot_);
  if (!pack) {
    g.setColour(findColour(Skin::kBodyText, true));
    g.drawText(TRANS("No effect pack is installed for this slot"), getLocalBounds(), Justification::centred);
    return;
  }
  for (int i = 0; i < numParams(); ++i)
    drawLabelForComponent(g, String(pack->params[i].display).toUpperCase(), knobs_[i].get());
}

void PackSection::resized() {
  const float ratio_x = getWidth() / kPackW, ratio_y = getHeight() / kPackH;
  const int n = numParams();
  const int rows = std::max(1, (n + kColumns - 1) / kColumns);
  const float cell_w = (kPackW - 40.0f) / kColumns, cell_h = (kPackH - 8.0f) / rows;
  for (int i = 0; i < kMaxKnobs; ++i) {
    if (i >= n) {
      knobs_[i]->setBounds(Rectangle<int>());
      continue;
    }
    const int row = i / kColumns, col = i % kColumns;
    // Rows with fewer knobs are centred.
    const int in_row = std::min(kColumns, n - row * kColumns);
    const float x0 = 20.0f + (kColumns - in_row) * cell_w * 0.5f;
    knobs_[i]->setBounds(Rectangle<int>(std::round((x0 + col * cell_w) * ratio_x), std::round((4.0f + row * cell_h) * ratio_y),
                                        std::round(cell_w * ratio_x), std::round(cell_h * ratio_y)));
  }
  SynthSection::resized();
}

void PackSection::setActive(bool active) {
  SynthSection::setActive(active);
}

void PackSection::setAllValues(vital::control_map& controls) {
  SynthSection::setAllValues(controls);
  repaintBackground();
}

Path PackSection::icon() {
  // A plug: a rounded body with two prongs.
  Path path;
  path.addRoundedRectangle(0.2f, 0.38f, 0.6f, 0.46f, 0.1f);
  path.addRectangle(0.33f, 0.12f, 0.1f, 0.3f);
  path.addRectangle(0.57f, 0.12f, 0.1f, 0.3f);
  return path;
}
