#!/usr/bin/env python3
"""Scaffolds a new shared effect: effects/<id>/ with a working gain effect (DSP, module, UI section, manifest).

    new_effect.py <id> "<Display Name>" --slot <n> [--skin-group "<Name>"]

<id> is the control prefix (lower case, digits and underscores). The slot is the next free effect type number.
Replace the gain with your own DSP, then run gen_effects.py in the hosts.
"""
import argparse, json, os, re, sys

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
LICENSE = "// VialFX - %(name)s. Licensed under GPL-3.0-or-later.\n"

DSP_H = LICENSE + """#pragma once

#include "processor.h"

namespace vital {

  class %(cls)s : public Processor {
    public:
      enum { kAudio, kGain, kNumInputs };
      enum { kAudioOut, kNumOutputs };

      %(cls)s();
      ~%(cls)s() override { }

      Processor* clone() const override {
        VITAL_ASSERT(false);
        return nullptr;
      }

      void process(int num_samples) override;
      void processWithInput(const poly_float* audio_in, int num_samples) override;
      void hardReset() override { gain_ = -1.0f; }

    private:
      float gain_ = -1.0f;   // smoothed gain; -1 until the first block

      JUCE_LEAK_DETECTOR(%(cls)s)
  };
} // namespace vital
"""

DSP_CPP = LICENSE + """#include "%(id)s.h"

#include <algorithm>

namespace vital {

  %(cls)s::%(cls)s() : Processor(kNumInputs, kNumOutputs) { }

  void %(cls)s::process(int num_samples) {
    processWithInput(input(kAudio)->source->buffer, num_samples);
  }

  void %(cls)s::processWithInput(const poly_float* audio_in, int num_samples) {
    poly_float* audio_out = output(kAudioOut)->buffer;
    // Controls arrive as signals; read the block-rate value from the first sample.
    const float target = std::min(std::max(input(kGain)->at(0)[0], 0.0f), 4.0f);
    if (gain_ < 0.0f)
      gain_ = target;
    const float step = (target - gain_) / std::max(num_samples, 1);
    for (int i = 0; i < num_samples; ++i) {
      gain_ += step;
      audio_out[i] = audio_in[i] * gain_;
    }
  }
} // namespace vital
"""

MOD_H = LICENSE + """#pragma once

#include "synth_constants.h"
#include "synth_module.h"

namespace vital {
  class %(cls)s;

  class %(cls)sModule : public SynthModule {
    public:
      %(cls)sModule();
      virtual ~%(cls)sModule();

      void init() override;
      void hardReset() override;
      void enable(bool enable) override;
      void setSampleRate(int sample_rate) override;
      void processWithInput(const poly_float* audio_in, int num_samples) override;

      Processor* clone() const override { return new %(cls)sModule(*this); }

    protected:
      %(cls)s* effect_;

      JUCE_LEAK_DETECTOR(%(cls)sModule)
  };
} // namespace vital
"""

MOD_CPP = LICENSE + """#include "%(id)s_module.h"

#include "%(id)s.h"

namespace vital {

  %(cls)sModule::%(cls)sModule() : SynthModule(0, 1), effect_(nullptr) { }

  %(cls)sModule::~%(cls)sModule() { }

  void %(cls)sModule::init() {
    effect_ = new %(cls)s();
    effect_->useOutput(output());
    addIdleProcessor(effect_);

    // One line per parameter: the control name is "<id>_<parameter>", exactly as in effect.json.
    effect_->plug(createMonoModControl("%(id)s_gain"), %(cls)s::kGain);

    SynthModule::init();
  }

  void %(cls)sModule::hardReset() {
    effect_->hardReset();
  }

  void %(cls)sModule::enable(bool enable) {
    SynthModule::enable(enable);
    process(1);
    if (!enable)
      effect_->hardReset();
  }

  void %(cls)sModule::setSampleRate(int sample_rate) {
    SynthModule::setSampleRate(sample_rate);
  }

  void %(cls)sModule::processWithInput(const poly_float* audio_in, int num_samples) {
    SynthModule::process(num_samples);
    effect_->processWithInput(audio_in, num_samples);
  }
} // namespace vital
"""

SEC_H = LICENSE + """#pragma once

#include "JuceHeader.h"
#include "synth_section.h"

class SynthButton;
class SynthSlider;

class %(cls)sSection : public SynthSection {
  public:
    %(cls)sSection(String name, const std::string& id);
    virtual ~%(cls)sSection();

    void paintBackground(Graphics& g) override;
    void paintBackgroundShadow(Graphics& g) override { if (isActive()) paintTabShadow(g); }
    void resized() override;

    // The icon of the effect in the effects list, in a 1x1 box.
    static Path icon();

  private:
    std::unique_ptr<SynthButton> on_;
    std::unique_ptr<SynthSlider> gain_;
    std::string id_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(%(cls)sSection)
};
"""

SEC_CPP = LICENSE + """#include "%(id)s_section.h"

#include "skin.h"
#include "synth_button.h"
#include "synth_slider.h"

namespace {
  constexpr float kW = 580.0f, kH = 136.5f;   // the design size of an effect section; everything scales from it
}

%(cls)sSection::%(cls)sSection(String name, const std::string& id) : SynthSection(name), id_(id) {
  // Always build control names from id_: a copy of the effect has a different id ("%(id)s_2").
  gain_ = std::make_unique<SynthSlider>(id_ + "_gain");
  addSlider(gain_.get());
  gain_->setSliderStyle(Slider::RotaryHorizontalVerticalDrag);

  on_ = std::make_unique<SynthButton>(id_ + "_on");
  addButton(on_.get());
  setActivator(on_.get());
  setSkinOverride(Skin::%(enum)s);
}

%(cls)sSection::~%(cls)sSection() { }

void %(cls)sSection::paintBackground(Graphics& g) {
  SynthSection::paintBackground(g);
  setLabelFont(g);
  drawLabelForComponent(g, TRANS("GAIN"), gain_.get());
}

void %(cls)sSection::resized() {
  const float ratio_x = getWidth() / kW, ratio_y = getHeight() / kH;
  gain_->setBounds(Rectangle<int>(std::round(250.0f * ratio_x), std::round(30.0f * ratio_y),
                                  std::round(80.0f * ratio_x), std::round(70.0f * ratio_y)));
  SynthSection::resized();
}

Path %(cls)sSection::icon() {
  Path path;
  path.startNewSubPath(0.1f, 0.8f);
  path.lineTo(0.9f, 0.2f);
  Path stroked;
  PathStrokeType(0.12f).createStrokedPath(stroked, path);
  return stroked;
}
"""


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("id")
    ap.add_argument("name")
    ap.add_argument("--slot", type=int, required=True)
    ap.add_argument("--skin-group")
    a = ap.parse_args()
    if not re.fullmatch(r"[a-z][a-z0-9_]*", a.id):
        sys.exit("error: id must be lower case letters, digits and underscores")
    d = os.path.join(ROOT, "effects", a.id)
    if os.path.exists(d):
        sys.exit("error: %s already exists" % d)
    cls = re.sub(r"[^A-Za-z0-9]", "", a.name)
    v = {"id": a.id, "name": a.name, "cls": cls, "enum": "k" + cls}
    os.makedirs(d)
    for fn, tpl in [("%s.h" % a.id, DSP_H), ("%s.cpp" % a.id, DSP_CPP), ("%s_module.h" % a.id, MOD_H),
                    ("%s_module.cpp" % a.id, MOD_CPP), ("%s_section.h" % a.id, SEC_H), ("%s_section.cpp" % a.id, SEC_CPP)]:
        with open(os.path.join(d, fn), "w") as f:
            f.write(tpl % v)
    manifest = {
        "id": a.id, "slot": a.slot, "name": a.name, "title": a.name.upper(), "skin_group": a.skin_group or a.name,
        "description": "",
        "module": {"header": "%s_module.h" % a.id, "class": cls + "Module"},
        "section": {"header": "%s_section.h" % a.id, "class": cls + "Section"},
        "sources": {"synthesis": ["%s.cpp" % a.id, "%s_module.cpp" % a.id], "interface": ["%s_section.cpp" % a.id]},
        "params": [
            {"id": "on", "min": 0.0, "max": 1.0, "default": 0.0, "post_offset": 0.0, "display_multiply": 1.0,
             "scale": "kIndexed", "units": "", "display": a.name + " Switch", "strings": "kOffOnNames"},
            {"id": "gain", "min": 0.0, "max": 4.0, "default": 1.0, "post_offset": 0.0, "display_multiply": 1.0,
             "scale": "kLinear", "units": " x", "display": a.name + " Gain"},
        ],
        "skin_overrides": {"Power Button On": "ff6d8cf0", "Rotary Arc": "ff6d8cf0", "Widget Fill Center": -1.0,
                           "Widget Primary 1": "ff6d8cf0", "Widget Primary 2": "ff9bb0ff",
                           "Widget Primary Disabled": "ff666666", "Widget Secondary 1": "666d8cf0",
                           "Widget Secondary 2": "669bb0ff", "Widget Secondary Disabled": "ff4c4c4c"},
        "credits": ""
    }
    with open(os.path.join(d, "effect.json"), "w") as f:
        json.dump(manifest, f, indent=2)
        f.write("\n")
    print("created %s; edit it, then run gen_effects.py in each host" % d)


if __name__ == "__main__":
    main()
