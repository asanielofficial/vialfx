// VialFX - generic effect slot that runs a loadable effect pack. Licensed under GPL-3.0-or-later.
#include "pack_module.h"

#include <cmath>
#include <string>

namespace vital {

  PackModule::PackModule(int slot) : SynthModule(0, 1), slot_(slot) {
    left_.resize(kMaxBufferSize);
    right_.resize(kMaxBufferSize);
    out_left_.resize(kMaxBufferSize);
    out_right_.resize(kMaxBufferSize);
  }

  PackModule::~PackModule() { destroyInstance(); }

  void PackModule::init() {
    const std::string prefix = "packfx" + std::to_string(slot_) + "_p";
    sink_ = new PackControlSink();
    addIdleProcessor(sink_);
    for (int i = 0; i < vial_packs::kMaxPackParams; ++i)
      sink_->plug(createMonoModControl(prefix + std::to_string(i)), i);
    SynthModule::init();
    bind();
  }

  void PackModule::destroyInstance() {
    void* instance = instance_.exchange(nullptr);
    if (instance && api_)
      api_->destroy(instance);
  }

  void PackModule::bind() {
    if (instance_.load())
      return;
    const vial_packs::Pack* pack = vial_packs::Registry::get().slot(slot_);
    const VialEffectApi* api = pack ? pack->api.load() : nullptr;
    if (!api)
      return;
    void* instance = api->create(sample_rate_, kMaxBufferSize, 2, nullptr);
    if (!instance)
      return;
    api_ = api;
    num_params_ = static_cast<int>(pack->params.size());
    for (bool& s : has_sent_)
      s = false;
    instance_.store(instance);
  }

  void PackModule::hardReset() {
    void* instance = instance_.load();
    if (instance && api_->reset)
      api_->reset(instance);
  }

  void PackModule::enable(bool enable) {
    SynthModule::enable(enable);
    process(1);
    if (!enable)
      hardReset();
  }

  void PackModule::setSampleRate(int sample_rate) {
    SynthModule::setSampleRate(sample_rate);
    if (sample_rate != sample_rate_) {
      sample_rate_ = sample_rate;
      destroyInstance();   // the pack is created for one sample rate
    }
    bind();
  }

  void PackModule::processWithInput(const poly_float* audio_in, int num_samples) {
    SynthModule::process(num_samples);
    poly_float* out = output(0)->buffer;
    void* instance = instance_.load();
    if (!instance) {   // no pack (missing, still loading or failed): the effect is bypassed
      for (int i = 0; i < num_samples; ++i)
        out[i] = audio_in[i];
      return;
    }

    for (int p = 0; p < num_params_; ++p) {
      const float value = sink_->input(p)->source->buffer[0][0];
      if (!has_sent_[p] || value != sent_[p]) {
        has_sent_[p] = true;
        api_->set_param(instance, p, value);
        sent_[p] = value;
      }
    }
    for (int i = 0; i < num_samples; ++i) {
      left_[i] = audio_in[i][0];
      right_[i] = audio_in[i][1];
    }
    const float* in[2] = { left_.data(), right_.data() };
    float* result[2] = { out_left_.data(), out_right_.data() };
    api_->process(instance, in, result, num_samples);
    for (int i = 0; i < num_samples; ++i)
      out[i] = poly_float(out_left_[i], out_right_[i]);
  }
} // namespace vital
