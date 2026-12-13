// VialFX - Ultracomb section. Licensed under GPL-3.0-or-later.
#include "ultracomb_section.h"

#include "fonts.h"
#include "open_gl_line_renderer.h"
#include "skin.h"
#include "synth_button.h"
#include "synth_gui_interface.h"
#include "synth_slider.h"
#include "ultracomb.h"

#include <cmath>
#include <complex>

// Frequency response of the effect (log frequency, dB), drawn from the controls. With a frequency shift the notches
// slide along the spectrum: the shifted wet path rotates against the dry path, which the picture animates (slowed down).
class UltracombViewer : public OpenGlLineRenderer {
  public:
    static constexpr int kResolution = 256;
    static constexpr float kMinHz = 20.0f, kMaxHz = 20000.0f, kTopDb = 9.0f, kBottomDb = -30.0f;
    static constexpr float kDisplayRate = 0.12f;   // the picture turns at this fraction of the real shift rate

    UltracombViewer() : OpenGlLineRenderer(kResolution), last_ms_(Time::getMillisecondCounterHiRes()) {
      setFill(true);
      setFillCenter(-1.0f);
    }

    void setControls(SynthSlider* flanging, SynthSlider* chaos, SynthSlider* phasing, SynthSlider* speed,
                     SynthSlider* multiplier, SynthSlider* strength, SynthSlider* low_cut, SynthSlider* high_cut) {
      flanging_ = flanging; chaos_ = chaos; phasing_ = phasing; speed_ = speed; multiplier_ = multiplier;
      strength_ = strength; low_cut_ = low_cut; high_cut_ = high_cut;
    }

    void render(OpenGlWrapper& open_gl, bool animate) override {
      setLineWidth(findValue(Skin::kWidgetLineWidth) * 1.6f);
      float fill_fade = findValue(Skin::kWidgetFillFade);

      glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
      glEnable(GL_BLEND);
      setViewPort(open_gl);

      double now = Time::getMillisecondCounterHiRes();
      float dt = static_cast<float>(std::min(now - last_ms_, 100.0) * 0.001);
      last_ms_ = now;
      if (flanging_ && animate)
        turns_ = std::fmod(turns_ + dt * kDisplayRate * static_cast<float>(speed_->getValue()), 1.0f);

      drawCurve();
      Colour fill_to = findColour(Skin::kWidgetSecondary1, true);
      setColor(findColour(Skin::kWidgetPrimary1, true));
      setFillColors(fill_to.withMultipliedAlpha(1.0f - fill_fade), fill_to);
      OpenGlLineRenderer::render(open_gl, animate);
    }

  private:
    using Complex = std::complex<float>;

    static float lr4Window(float f, float low, float high) {
      // Linkwitz-Riley 4th order band: 24 dB per octave outside [low, high].
      float lo = 1.0f / (1.0f + std::pow(low / f, 8.0f));
      float hi = 1.0f / (1.0f + std::pow(f / high, 8.0f));
      return lo * hi;
    }

    void drawCurve() {
      const float width = getWidth(), height = getHeight();
      if (!flanging_ || width <= 0.0f)
        return;
      const float sample_rate = 48000.0f;
      const float wet_seconds = std::pow(static_cast<float>(flanging_->getValue()), 4.0f) * vital::Ultracomb::kMaxDelaySeconds;
      const float dry_seconds = std::pow(static_cast<float>(chaos_->getValue()), 4.0f) * vital::Ultracomb::kMaxDelaySeconds;
      const float strength = static_cast<float>(strength_->getValue());
      const float multiplier = static_cast<float>(multiplier_->getValue());
      const float low = std::pow(2.0f, static_cast<float>(low_cut_->getValue()));
      const float high = std::max(std::pow(2.0f, static_cast<float>(high_cut_->getValue())), low);
      const bool shifting = std::fabs(speed_->getValue()) > 1.0e-3;
      const float rotation = shifting ? turns_ * 2.0f * 3.14159265f : 0.0f;

      float ap_frequency, ap_q;
      vital::Ultracomb::phasingToAllpass(static_cast<float>(phasing_->getValue()), sample_rate, ap_frequency, ap_q);
      const float w0 = 2.0f * 3.14159265f * std::min(ap_frequency, 0.49f * sample_rate) / sample_rate;
      const float alpha = std::sin(w0) / (2.0f * ap_q), cosw = std::cos(w0), a0 = 1.0f + alpha;
      const float b0 = (1.0f - alpha) / a0, b1 = -2.0f * cosw / a0, b2 = 1.0f, a1 = b1, a2 = b0;

      const int full = static_cast<int>(multiplier);
      const float fraction = multiplier - full;
      // (copies of the constants: std::min and std::max take references, which need a definition under C++14)
      const int max_stages = vital::Ultracomb::kMaxStages;
      const float top_db = kTopDb, bottom_db = kBottomDb;
      const int used = std::min(full + (fraction > 1.0e-4f ? 1 : 0), max_stages);

      for (int i = 0; i < kResolution; ++i) {
        const float x = i / (kResolution - 1.0f);
        const float f = kMinHz * std::pow(kMaxHz / kMinHz, x);
        const float w = 2.0f * 3.14159265f * f / sample_rate;
        const Complex z1 = std::polar(1.0f, -w), z2 = std::polar(1.0f, -2.0f * w);
        const Complex allpass = (b0 + b1 * z1 + b2 * z2) / (1.0f + a1 * z1 + a2 * z2);
        Complex notches(1.0f, 0.0f);
        for (int k = 0; k < vital::Ultracomb::kNumAllpass; ++k)
          notches *= allpass;

        Complex chain(1.0f, 0.0f);
        for (int s = 0; s < used; ++s) {
          const float dry_delay = vital::Ultracomb::stageDelay(dry_seconds, s);
          const float wet_delay = vital::Ultracomb::stageDelay(wet_seconds, s);
          const Complex dry = std::polar(1.0f, -2.0f * 3.14159265f * f * dry_delay);
          const Complex wet = std::polar(1.0f, -2.0f * 3.14159265f * f * wet_delay - rotation) * notches;
          const Complex stage = 0.5f * (dry + wet);
          chain *= (s < full) ? stage : Complex(1.0f, 0.0f) + (stage - Complex(1.0f, 0.0f)) * fraction;
        }

        const Complex mixed = Complex(1.0f, 0.0f) + (chain - Complex(1.0f, 0.0f)) * strength;
        const float band = lr4Window(f, low, high);
        const Complex total = Complex(1.0f, 0.0f) + (mixed - Complex(1.0f, 0.0f)) * band;

        float db = 20.0f * std::log10(std::max(std::abs(total), 1.0e-4f));
        db = std::min(std::max(db, bottom_db), top_db);
        float y = (top_db - db) / (top_db - bottom_db);
        setXAt(i, width * x);
        setYAt(i, height * (0.05f + 0.9f * y));
      }
    }

    SynthSlider *flanging_ = nullptr, *chaos_ = nullptr, *phasing_ = nullptr, *speed_ = nullptr;
    SynthSlider *multiplier_ = nullptr, *strength_ = nullptr, *low_cut_ = nullptr, *high_cut_ = nullptr;
    double last_ms_;
    float turns_ = 0.0f;
};

namespace {
  constexpr float kW = 580.0f, kH = 136.5f;
}

UltracombSection::UltracombSection(String name, const std::string& id) : SynthSection(name), id_(id) {
  auto knob = [&](std::unique_ptr<SynthSlider>& slider, const std::string& param) {
    slider = std::make_unique<SynthSlider>(param);
    addSlider(slider.get());
    slider->setSliderStyle(Slider::RotaryHorizontalVerticalDrag);
  };
  knob(flanging_, id_ + "_flanging");
  knob(chaos_, id_ + "_chaos");
  knob(phasing_, id_ + "_phasing");
  knob(speed_, id_ + "_speed");
  knob(multiplier_, id_ + "_multiplier");
  knob(strength_, id_ + "_strength");
  knob(low_cut_, id_ + "_low_cut");
  knob(high_cut_, id_ + "_high_cut");
  speed_->setBipolar();

  viewer_ = std::make_unique<UltracombViewer>();
  viewer_->setControls(flanging_.get(), chaos_.get(), phasing_.get(), speed_.get(), multiplier_.get(),
                       strength_.get(), low_cut_.get(), high_cut_.get());
  addOpenGlComponent(viewer_.get());

  on_ = std::make_unique<SynthButton>(id_ + "_on");
  addButton(on_.get());
  setActivator(on_.get());
  setSkinOverride(Skin::kUltracomb);
}

UltracombSection::~UltracombSection() { }

void UltracombSection::paintBackground(Graphics& g) {
  SynthSection::paintBackground(g);
  setLabelFont(g);

  const float ratio_x = getWidth() / kW, ratio_y = getHeight() / kH;
  g.setColour(findColour(Skin::kWidgetBackground, true));
  g.fillRoundedRectangle(std::round(129.0f * ratio_x), std::round(6.0f * ratio_y), std::round(200.0f * ratio_x),
                         std::round(124.0f * ratio_y), findValue(Skin::kWidgetRoundedCorner) * 1.5f);

  drawLabelForComponent(g, TRANS("FLANGING"), flanging_.get());
  drawLabelForComponent(g, TRANS("CHAOS"), chaos_.get());
  drawLabelForComponent(g, TRANS("PHASING"), phasing_.get());
  drawLabelForComponent(g, TRANS("SPEED"), speed_.get());
  drawLabelForComponent(g, TRANS("MULTIPLIER"), multiplier_.get());
  drawLabelForComponent(g, TRANS("STRENGTH"), strength_.get());
  drawLabelForComponent(g, TRANS("LOW CUT"), low_cut_.get());
  drawLabelForComponent(g, TRANS("HIGH CUT"), high_cut_.get());
}

void UltracombSection::resized() {
  const float ratio_x = getWidth() / kW, ratio_y = getHeight() / kH;
  auto rect = [&](float x, float y, float w, float h) {
    return Rectangle<int>(std::round(x * ratio_x), std::round(y * ratio_y),
                          std::round(w * ratio_x), std::round(h * ratio_y));
  };

  flanging_->setBounds(rect(38.0f, 3.0f, 85.0f, 66.0f));
  chaos_->setBounds(rect(38.0f, 69.0f, 85.0f, 66.0f));
  viewer_->setBounds(rect(129.0f, 6.0f, 200.0f, 124.0f));
  phasing_->setBounds(rect(336.0f, 3.0f, 78.0f, 66.0f));
  speed_->setBounds(rect(418.0f, 3.0f, 78.0f, 66.0f));
  multiplier_->setBounds(rect(500.0f, 3.0f, 78.0f, 66.0f));
  strength_->setBounds(rect(336.0f, 69.0f, 78.0f, 66.0f));
  low_cut_->setBounds(rect(418.0f, 69.0f, 78.0f, 66.0f));
  high_cut_->setBounds(rect(500.0f, 69.0f, 78.0f, 66.0f));

  SynthSection::resized();
}

void UltracombSection::setActive(bool active) {
  SynthSection::setActive(active);
}

Path UltracombSection::icon() {
  // A comb: notches that slide (a row of teeth under a shifting wave).
  Path path;
  path.startNewSubPath(0.0f, 0.5f);
  for (int i = 0; i <= 32; ++i) {
    float x = i / 32.0f;
    path.lineTo(x, 0.5f - 0.35f * std::fabs(std::sin(x * 4.5f * MathConstants<float>::pi)));
  }
  Path stroked;
  PathStrokeType(0.1f).createStrokedPath(stroked, path);
  return stroked;
}
