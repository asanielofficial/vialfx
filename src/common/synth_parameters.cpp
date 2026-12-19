/* Copyright 2013-2019 Matt Tytel
 *
 * vital is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * vital is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with vital.  If not, see <http://www.gnu.org/licenses/>.
 */

#include "synth_parameters.h"

#include "compressor.h"
#include "distortion.h"
#include "digital_svf.h"
#include "synth_constants.h"
#include "random_lfo.h"
#include "synth_lfo.h"
#include "synth_oscillator.h"
#include "synth_strings.h"
#include "voice_handler.h"
#include "build_channel.h"
#include "../../third_party/vial-effects/loader/pack_registry.h"
#include "wavetable.h"
#include "utils.h"

#include <cfloat>

namespace {
  // Looks up how many entries a strings:: array has, so indexed parameters can never read past its end.
  int getStringLookupSize(const std::string* lookup) {
    if (lookup == nullptr)
      return 0;
    if (lookup == strings::kOffOnNames)
      return sizeof(strings::kOffOnNames) / sizeof(strings::kOffOnNames[0]);
    if (lookup == strings::kWavetableDimensionNames)
      return sizeof(strings::kWavetableDimensionNames) / sizeof(strings::kWavetableDimensionNames[0]);
    if (lookup == strings::kOversamplingNames)
      return sizeof(strings::kOversamplingNames) / sizeof(strings::kOversamplingNames[0]);
    if (lookup == strings::kDelayStyleNames)
      return sizeof(strings::kDelayStyleNames) / sizeof(strings::kDelayStyleNames[0]);
    if (lookup == strings::kCompressorBandNames)
      return sizeof(strings::kCompressorBandNames) / sizeof(strings::kCompressorBandNames[0]);
    if (lookup == strings::kCompressorBandShortNames)
      return sizeof(strings::kCompressorBandShortNames) / sizeof(strings::kCompressorBandShortNames[0]);
    if (lookup == strings::kPresetStyleNames)
      return sizeof(strings::kPresetStyleNames) / sizeof(strings::kPresetStyleNames[0]);
    if (lookup == strings::kUnisonStackNames)
      return sizeof(strings::kUnisonStackNames) / sizeof(strings::kUnisonStackNames[0]);
    if (lookup == strings::kFilterStyleNames)
      return sizeof(strings::kFilterStyleNames) / sizeof(strings::kFilterStyleNames[0]);
    if (lookup == strings::kDiodeStyleNames)
      return sizeof(strings::kDiodeStyleNames) / sizeof(strings::kDiodeStyleNames[0]);
    if (lookup == strings::kCombStyleNames)
      return sizeof(strings::kCombStyleNames) / sizeof(strings::kCombStyleNames[0]);
    if (lookup == strings::kFrequencySyncNames)
      return sizeof(strings::kFrequencySyncNames) / sizeof(strings::kFrequencySyncNames[0]);
    if (lookup == strings::kDistortionTypeShortNames)
      return sizeof(strings::kDistortionTypeShortNames) / sizeof(strings::kDistortionTypeShortNames[0]);
    if (lookup == strings::kDistortionTypeNames)
      return sizeof(strings::kDistortionTypeNames) / sizeof(strings::kDistortionTypeNames[0]);
    if (lookup == strings::kDistortionFilterOrderNames)
      return sizeof(strings::kDistortionFilterOrderNames) / sizeof(strings::kDistortionFilterOrderNames[0]);
    if (lookup == strings::kFilterModelNames)
      return sizeof(strings::kFilterModelNames) / sizeof(strings::kFilterModelNames[0]);
    if (lookup == strings::kPredefinedWaveformNames)
      return sizeof(strings::kPredefinedWaveformNames) / sizeof(strings::kPredefinedWaveformNames[0]);
    if (lookup == strings::kEffectOrder)
      return sizeof(strings::kEffectOrder) / sizeof(strings::kEffectOrder[0]);
    if (lookup == strings::kSyncedFrequencyNames)
      return sizeof(strings::kSyncedFrequencyNames) / sizeof(strings::kSyncedFrequencyNames[0]);
    if (lookup == strings::kSmoothModeNames)
      return sizeof(strings::kSmoothModeNames) / sizeof(strings::kSmoothModeNames[0]);
    if (lookup == strings::kSyncShortNames)
      return sizeof(strings::kSyncShortNames) / sizeof(strings::kSyncShortNames[0]);
    if (lookup == strings::kSyncNames)
      return sizeof(strings::kSyncNames) / sizeof(strings::kSyncNames[0]);
    if (lookup == strings::kRandomShortNames)
      return sizeof(strings::kRandomShortNames) / sizeof(strings::kRandomShortNames[0]);
    if (lookup == strings::kRandomNames)
      return sizeof(strings::kRandomNames) / sizeof(strings::kRandomNames[0]);
    if (lookup == strings::kPaintPatternNames)
      return sizeof(strings::kPaintPatternNames) / sizeof(strings::kPaintPatternNames[0]);
    if (lookup == strings::kVoicePriorityNames)
      return sizeof(strings::kVoicePriorityNames) / sizeof(strings::kVoicePriorityNames[0]);
    if (lookup == strings::kVoiceOverrideNames)
      return sizeof(strings::kVoiceOverrideNames) / sizeof(strings::kVoiceOverrideNames[0]);
    if (lookup == strings::kEqHighModeNames)
      return sizeof(strings::kEqHighModeNames) / sizeof(strings::kEqHighModeNames[0]);
    if (lookup == strings::kEqBandModeNames)
      return sizeof(strings::kEqBandModeNames) / sizeof(strings::kEqBandModeNames[0]);
    if (lookup == strings::kEqLowModeNames)
      return sizeof(strings::kEqLowModeNames) / sizeof(strings::kEqLowModeNames[0]);
    if (lookup == strings::kPhaseDistortionNames)
      return sizeof(strings::kPhaseDistortionNames) / sizeof(strings::kPhaseDistortionNames[0]);
    if (lookup == strings::kSpectralMorphNames)
      return sizeof(strings::kSpectralMorphNames) / sizeof(strings::kSpectralMorphNames[0]);
    if (lookup == strings::kStereoModeNames)
      return sizeof(strings::kStereoModeNames) / sizeof(strings::kStereoModeNames[0]);
    if (lookup == strings::kFxSpectralNames)
      return sizeof(strings::kFxSpectralNames) / sizeof(strings::kFxSpectralNames[0]);
    if (lookup == strings::kDiceNames)
      return sizeof(strings::kDiceNames) / sizeof(strings::kDiceNames[0]);
    if (lookup == strings::kFftSizeNames)
      return sizeof(strings::kFftSizeNames) / sizeof(strings::kFftSizeNames[0]);
    if (lookup == strings::kWarpNames)
      return sizeof(strings::kWarpNames) / sizeof(strings::kWarpNames[0]);
    if (lookup == strings::kDestinationNames)
      return sizeof(strings::kDestinationNames) / sizeof(strings::kDestinationNames[0]);
    return 0;
  }
} // namespace

namespace vital {

  bool compareValueDetails(const ValueDetails* a, const ValueDetails* b) {
    if (a->version_added != b->version_added)
      return a->version_added < b->version_added;
    
    return a->name.compare(b->name) < 0;
  }

  using namespace constants;
  static const std::string kIdDelimiter = "_";
  static const std::string kEnvIdPrefix = "env";
  static const std::string kLfoIdPrefix = "lfo";
  static const std::string kRandomIdPrefix = "random";
  static const std::string kOscIdPrefix = "osc";
  static const std::string kFilterIdPrefix = "filter";
  static const std::string kModulationIdPrefix = "modulation";
  static const std::string kNameDelimiter = " ";
  static const std::string kEnvNamePrefix = "Envelope";
  static const std::string kLfoNamePrefix = "LFO";
  static const std::string kRandomNamePrefix = "Random LFO";
  static const std::string kOscNamePrefix = "Oscillator";
  static const std::string kFilterNamePrefix = "Filter";
  static const std::string kModulationNamePrefix = "Modulation";

#if VITAL_FX
  // The effects of the FX build can also follow the played note (the last choice of the sync list is Keytrack).
  static constexpr double kEffectSyncMax = 4.0;
#else
  static constexpr double kEffectSyncMax = 3.0;
#endif

  const ValueDetails ValueDetailsLookup::parameter_list[] = {
    { "bypass", 0x000702, 0.0, 1.0, 0.0, 0.0, 60.0,
      ValueDetails::kIndexed, false, "", "Bypass", nullptr },
    { "beats_per_minute", 0x000000, 0.333333333, 5.0, 2.0, 0.0, 60.0,
      ValueDetails::kLinear, false, "", "Beats Per Minute", nullptr },
    { "delay_dry_wet", 0x000000, 0.0, 1.0, 0.3334, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Delay Mix", nullptr },
    { "delay_feedback", 0x000000, -1.0, 1.0, 0.5, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Delay Feedback", nullptr },
    { "delay_frequency", 0x000000, -2.0, 9.0, 2.0, 0.0, 1.0,
      ValueDetails::kExponential, true, " secs", "Delay Frequency", nullptr },
    { "delay_aux_frequency", 0x000507, -2.0, 9.0, 2.0, 0.0, 1.0,
      ValueDetails::kExponential, true, " secs", "Delay Frequency 2", nullptr },
    { "delay_on", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Delay Switch", strings::kOffOnNames },
    { "delay_style", 0x000000, 0.0, 3.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Delay Style", strings::kDelayStyleNames },
    { "delay_filter_cutoff", 0x000000, 8.0, 136.0, 60.0, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Delay Filter Cutoff", nullptr },
    { "delay_filter_spread", 0x000000, 0.0, 1.0, 1.0, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Delay Filter Spread", nullptr },
    { "delay_sync", 0x000000, 0.0, kEffectSyncMax, 1.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Delay Sync", strings::kFrequencySyncNames },
    { "delay_tempo", 0x000000, 4.0, 12.0, 9.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Delay Tempo", strings::kSyncedFrequencyNames },
    { "delay_keytrack_transpose", 0x000000, -60.0, 36.0, -12.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Delay Keytrack Transpose", nullptr },
    { "delay_keytrack_tune", 0x000000, -1.0, 1.0, 0.0, 0.0, 100.0,
      ValueDetails::kLinear, false, "", "Delay Keytrack Tune", nullptr },
    { "delay_aux_sync", 0x000507, 0.0, kEffectSyncMax, 1.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Delay Sync 2", strings::kFrequencySyncNames },
    { "delay_aux_tempo", 0x000507, 4.0, 12.0, 9.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Delay Tempo 2", strings::kSyncedFrequencyNames },
    { "delay_aux_keytrack_transpose", 0x000507, -60.0, 36.0, -12.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Delay 2 Keytrack Transpose", nullptr },
    { "delay_aux_keytrack_tune", 0x000507, -1.0, 1.0, 0.0, 0.0, 100.0,
      ValueDetails::kLinear, false, "", "Delay 2 Keytrack Tune", nullptr },
    { "distortion_on", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Distortion Switch", strings::kOffOnNames },
    { "distortion_type", 0x000000, 0.0, Distortion::kNumTypes - 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Distortion Type", strings::kDistortionTypeNames },
    { "distortion_drive", 0x000000, Distortion::kMinDrive, Distortion::kMaxDrive, 0.0, 0.0, 1.0,
      ValueDetails::kLinear, false, " dB", "Distortion Drive", nullptr },
    { "distortion_mix", 0x000000, 0.0, 1.0, 1.0, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Distortion Mix", nullptr },
    { "distortion_filter_order", 0x000000, 0.0, 2.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Distortion Filter Order", strings::kDistortionFilterOrderNames },
    { "distortion_filter_cutoff", 0x000000, 8.0, 136.0, 80.0, 0.0, 1.0,
      ValueDetails::kLinear, false, " semitones", "Distortion Filter Cutoff", nullptr },
    { "distortion_filter_resonance", 0x000000, 0.0, 1.0, 0.5, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Distortion Filter Resonance", nullptr },
    { "distortion_filter_blend", 0x000000, 0.0, 2.0, 0.0, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Distortion Filter Blend", nullptr },
    { "distortion_stages", 0x000000, 1.0, 8.0, 1.0, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Distortion Stages", nullptr },
    { "legato", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Legato", strings::kOffOnNames },
    { "macro_control_1", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Macro 1", nullptr },
    { "macro_control_2", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Macro 2", nullptr },
    { "macro_control_3", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Macro 3", nullptr },
    { "macro_control_4", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Macro 4", nullptr },
    { "macro_control_5", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Macro 5", nullptr },
    { "macro_control_6", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Macro 6", nullptr },
    { "macro_control_7", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Macro 7", nullptr },
    { "macro_control_8", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Macro 8", nullptr },
    { "pointmod_1", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Point Modulation 1", nullptr },
    { "pointmod_2", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Point Modulation 2", nullptr },
    { "pointmod_3", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Point Modulation 3", nullptr },
    { "pointmod_4", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Point Modulation 4", nullptr },
    { "pointmod_5", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Point Modulation 5", nullptr },
    { "pointmod_6", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Point Modulation 6", nullptr },
    { "pointmod_7", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Point Modulation 7", nullptr },
    { "pointmod_8", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Point Modulation 8", nullptr },
    { "pointmod_9", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Point Modulation 9", nullptr },
    { "pointmod_10", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Point Modulation 10", nullptr },
    { "pointmod_11", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Point Modulation 11", nullptr },
    { "pointmod_12", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Point Modulation 12", nullptr },
    { "pointmod_13", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Point Modulation 13", nullptr },
    { "pointmod_14", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Point Modulation 14", nullptr },
    { "pointmod_15", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Point Modulation 15", nullptr },
    { "pointmod_16", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Point Modulation 16", nullptr },
    { "pointmod_17", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Point Modulation 17", nullptr },
    { "pointmod_18", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Point Modulation 18", nullptr },
    { "pointmod_19", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Point Modulation 19", nullptr },
    { "pointmod_20", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Point Modulation 20", nullptr },
    { "pointmod_21", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Point Modulation 21", nullptr },
    { "pointmod_22", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Point Modulation 22", nullptr },
    { "pointmod_23", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Point Modulation 23", nullptr },
    { "pointmod_24", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Point Modulation 24", nullptr },
    { "pointmod_25", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Point Modulation 25", nullptr },
    { "pointmod_26", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Point Modulation 26", nullptr },
    { "pointmod_27", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Point Modulation 27", nullptr },
    { "pointmod_28", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Point Modulation 28", nullptr },
    { "pointmod_29", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Point Modulation 29", nullptr },
    { "pointmod_30", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Point Modulation 30", nullptr },
    { "pointmod_31", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Point Modulation 31", nullptr },
    { "pointmod_32", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Point Modulation 32", nullptr },
    { "pitch_bend_range", 0x000000, 0.0, 48.0, 2.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, " semitones", "Pitch Bend Range", nullptr },
    { "polyphony", 0x000000, 1.0, kMaxPolyphony - 1, 8.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, " voices", "Polyphony", nullptr },
    { "voice_tune", 0x000000, -1.0, 1.0, 0.0, 0.0, 100.0,
      ValueDetails::kLinear, false, " cents", "Voice Tune", nullptr },
    { "voice_transpose", 0x000604, -48.0, 48.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Voice Transpose", nullptr },
    { "voice_amplitude", 0x000000, 0.0, 1.0, 1.0, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Voice Amplitude", nullptr },
    { "stereo_routing", 0x000000, 0.0, 1.0, 1.0, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Stereo Routing", nullptr },
    { "stereo_mode", 0x000605, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Stereo Mode", strings::kStereoModeNames },
    { "portamento_time", 0x000000, -10.0, 4.0, -10.0, 0.0, 1.0,
      ValueDetails::kExponential, false, " secs", "Portamento Time", nullptr },
    { "portamento_slope", 0x000000, -8.0, 8.0, 0.0, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Portamento Slope", nullptr },
    { "portamento_force", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Portamento Force", strings::kOffOnNames },
    { "portamento_scale", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Portamento Scale", strings::kOffOnNames },
    { "reverb_pre_low_cutoff", 0x000000, 0.0, 128.0, 0.0, 0.0, 1.0,
      ValueDetails::kLinear, false, " semitones", "Reverb Pre Low Cutoff", nullptr },
    { "reverb_pre_high_cutoff", 0x000000, 0.0, 128.0, 110.0, 0.0, 1.0,
      ValueDetails::kLinear, false, " semitones", "Reverb Pre High Cutoff", nullptr },
    { "reverb_low_shelf_cutoff", 0x000000, 0.0, 128.0, 0.0, 0.0, 1.0,
      ValueDetails::kLinear, false, " semitones", "Reverb Low Cutoff", nullptr },
    { "reverb_low_shelf_gain", 0x000000, -6.0, 0.0, 0.0, 0.0, 1.0,
      ValueDetails::kLinear, false, " dB", "Reverb Low Gain", nullptr },
    { "reverb_high_shelf_cutoff", 0x000000, 0.0, 128.0, 90.0, 0.0, 1.0,
      ValueDetails::kLinear, false, " semitones", "Reverb High Cutoff", nullptr },
    { "reverb_high_shelf_gain", 0x000000, -6.0, 0.0, -1.0, 0.0, 1.0,
      ValueDetails::kLinear, false, " dB", "Reverb High Gain", nullptr },
    { "reverb_dry_wet", 0x000000, 0.0, 1.0, 0.25, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Reverb Mix", nullptr },
    { "reverb_delay", 0x000609, 0.0, 0.3, 0.0, 0.0, 1.0,
      ValueDetails::kLinear, false, " secs", "Reverb Delay", nullptr },
    { "reverb_decay_time", 0x000000, -6.0, 6.0, 0.0, 0.0, 1.0,
      ValueDetails::kExponential, false, " secs", "Reverb Decay Time", nullptr },
    { "reverb_size", 0x000506, 0.0, 1.0, 0.5, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Reverb Size", nullptr },
    { "reverb_chorus_amount", 0x000000, 0.0, 1.0, 0.223607, 0.0, 100.0,
      ValueDetails::kQuadratic, false, "%", "Reverb Chorus Amount", nullptr },
    { "reverb_chorus_frequency", 0x000000, -8.0, 3.0, -2.0, 0.0, 1.0,
      ValueDetails::kExponential, false, " Hz", "Reverb Chorus Frequency", nullptr },
    { "reverb_on", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Reverb Switch", strings::kOffOnNames },
    { "sub_on", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Sub Switch", strings::kOffOnNames },
    { "sub_direct_out", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Sub Direct Out", nullptr },
    { "sub_transpose", 0x000000, -48.0, 48.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Sub Transpose", nullptr },
    { "sub_transpose_quantize", 0x000000, 0.0, 8191.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Sub Transpose Quantize", nullptr },
    { "sub_tune", 0x000000, -1.0, 1.0, 0.0, 0.0, 100.0,
      ValueDetails::kLinear, false, "", "Sub Tune", nullptr },
    { "sub_level", 0x000000, 0.0, 1.0, 0.70710678119, 0.0, 1.0,
      ValueDetails::kQuadratic, false, "", "Sub Level", nullptr },
    { "sub_pan", 0x000000, -1.0, 1.0, 0.0, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Sub Pan", nullptr },
    { "sub_waveform", 0x000000, 0.0, PredefinedWaveFrames::kNumShapes - 1, 2.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Sub Osc Waveform", nullptr },
    { "sample_on", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Sample Switch", strings::kOffOnNames },
    { "sample_random_phase", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Sample Random Phase", strings::kOffOnNames },
    { "sample_keytrack", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Sample Keytrack", strings::kOffOnNames },
    { "sample_loop", 0x000000, 0.0, 1.0, 1.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Sample Loop", strings::kOffOnNames },
    { "sample_bounce", 0x000603, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Sample Bounce", strings::kOffOnNames },
    { "sample_transpose", 0x000000, -48.0, 48.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Sample Transpose", nullptr },
    { "sample_transpose_quantize", 0x000000, 0.0, 8191.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Sample Transpose Quantize", nullptr },
    { "sample_tune", 0x000000, -1.0, 1.0, 0.0, 0.0, 100.0,
      ValueDetails::kLinear, false, "", "Sample Tune", nullptr },
    { "sample_level", 0x000000, 0.0, 1.0, 0.70710678119, 0.0, 1.0,
      ValueDetails::kQuadratic, false, "", "Sample Level", nullptr },
    { "sample_destination", 0x000500, 0.0, constants::kNumSourceDestinations + constants::kNumEffects, 3.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Sample Destination", strings::kDestinationNames },
    { "sample_pan", 0x000000, -1.0, 1.0, 0.0, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Sample Pan", nullptr },
    { "velocity_track", 0x000000, -1.0, 1.0, 0.0, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Velocity Track", nullptr },
#if VITAL_FX
    // FX build: unity gain by default so an untouched plugin is a clean passthrough (raw 6400 = 0 dB).
    { "volume", 0x000000, 0.0, 7399.4404, 6400.0, -80, 1.0,
#else
    { "volume", 0x000000, 0.0, 7399.4404, 5473.0404, -80, 1.0,
#endif
      ValueDetails::kSquareRoot, false, "dB", "Volume", nullptr },
#if VITAL_FX
    // Input panels of the FX build. The knobs exist in the interface and are saved with presets, but the
    // spectral morph and distortion processing is not implemented yet (roadmap v0.2 / v0.3).
    { "input_spectral_morph_amount", 0x000000, 0.0, 1.0, 0.0, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Input Spectral Morph", nullptr },
    { "input_distortion_amount", 0x000000, 0.0, 1.0, 0.0, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Input Distortion", nullptr },
    { "sidechain_spectral_morph_amount", 0x000000, 0.0, 1.0, 0.0, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Sidechain Spectral Morph", nullptr },
    { "sidechain_distortion_amount", 0x000000, 0.0, 1.0, 0.0, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Sidechain Distortion", nullptr },
    // Where each input goes: Filter 1, Filter 2, Filter 1+2, Effects, Direct Out (same list as the synth's
    // oscillator destinations). Default is both filters, which passes audio through whichever filters are on.
    { "input_destination", 0x000500, 0.0, constants::kNumSourceDestinations - 1, 2.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Input Destination", strings::kDestinationNames },
    { "sidechain_destination", 0x000500, 0.0, constants::kNumSourceDestinations - 1, 2.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Sidechain Destination", strings::kDestinationNames },
    // Lane switch, level (knob 1.0 = unity gain, up to +6 dB) and pan for each input. The sidechain lane is
    // off by default.
    // Distortion warp mode (the knob amount is input_distortion_amount / sidechain_distortion_amount).
    // FM and RM need the sidechain as their modulator, so only the main lane offers them (the sidechain's menu hides
    // them; Table is offered by both lanes).
    { "input_distortion_type", 0x000000, 0.0, 9.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Input Warp Mode", strings::kWarpNames },
    { "sidechain_distortion_type", 0x000000, 0.0, 9.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Sidechain Warp Mode", strings::kWarpNames },
    // Order of the lane's two stages: 0 = spectral morph, then distortion warp; 1 = warp, then spectral morph.
    { "input_warp_first", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Input Warp Before Spectral", strings::kOffOnNames },
    { "sidechain_warp_first", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Sidechain Warp Before Spectral", strings::kOffOnNames },
    // Spectral morph mode (the knob amount is input_spectral_morph_amount / sidechain_spectral_morph_amount).
    // Vocode (the last mode) uses the sidechain lane, so only the main lane offers it.
    { "input_spectral_morph_type", 0x000000, 0.0, 16.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Input Spectral Mode", strings::kFxSpectralNames },
    { "sidechain_spectral_morph_type", 0x000000, 0.0, 16.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Sidechain Spectral Mode", strings::kFxSpectralNames },
    // Position slider of the drawable modes (Spectral Filter, Phaser, Flanger): where the swept filter sits, how
    // far the phase curve is applied, the flanger delay. Modulatable, so an LFO can drive it. (The drawn curves
    // and the Random Amplitudes seed are saved with the preset but are not parameters: they cannot be automated
    // or modulated.)
    // Random Amplitudes dice, a switch: every flip between 0% and 100% (automation or the dice button) scrambles the
    // pattern to a new random one, as if the dice had been pressed. The seed it leads to is saved with the preset.
    { "input_random_dice", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Input Random Dice", nullptr },
    { "sidechain_random_dice", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Sidechain Random Dice", nullptr },
    // Random Amplitudes shuffle: walks through a chain of patterns derived from the lane's dice seed (the dice
    // button picks the seed itself, which is saved with the preset). A modulation target.
    { "input_random_shuffle", 0x000000, 0.0, 1.0, 0.0, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Input Random Shuffle", nullptr },
    { "sidechain_random_shuffle", 0x000000, 0.0, 1.0, 0.0, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Sidechain Random Shuffle", nullptr },
    { "input_spectral_position", 0x000000, 0.0, 1.0, 0.5, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Input Spectral Position", nullptr },
    { "sidechain_spectral_position", 0x000000, 0.0, 1.0, 0.5, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Sidechain Spectral Position", nullptr },
    // Vocode settings (the main input only; the Vocoder menu of the spectral morph). Attack and release are log2 of
    // seconds. Formant shifts the modulator's bands up or down (+-12 semitones).
    { "input_vocoder_bands", 0x000000, 4.0, 64.0, 24.0, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Vocoder Bands", nullptr },
    { "input_vocoder_attack", 0x000000, -11.0, -3.0, -8.0, 0.0, 1000.0,
      ValueDetails::kExponential, false, " ms", "Vocoder Attack", nullptr },
    { "input_vocoder_release", 0x000000, -9.0, 0.0, -4.0, 0.0, 1000.0,
      ValueDetails::kExponential, false, " ms", "Vocoder Release", nullptr },
    { "input_vocoder_formant", 0x000000, -1.0, 1.0, 0.0, 0.0, 12.0,
      ValueDetails::kLinear, false, " st", "Vocoder Formant", nullptr },
    { "input_vocoder_flatten", 0x000000, 0.0, 1.0, 0.5, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Vocoder Flatten", nullptr },
    { "input_vocoder_noise", 0x000000, 0.0, 1.0, 0.5, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Vocoder Noise", nullptr },
    // Detail controls of the drawable spectral modes (Filter, Phaser, Flanger); 50% is the standard behaviour. Gain is
    // the output level (0 .. 2x); density, resonance and spread mean different things per mode (see the spectral
    // morph processor). All are modulation targets.
    { "input_spectral_gain", 0x000000, 0.0, 1.0, 0.5, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Input Spectral Gain", nullptr },
    { "input_spectral_density", 0x000000, 0.0, 1.0, 0.5, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Input Spectral Density", nullptr },
    { "input_spectral_resonance", 0x000000, 0.0, 1.0, 0.5, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Input Spectral Resonance", nullptr },
    { "input_spectral_spread", 0x000000, 0.0, 1.0, 0.5, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Input Spectral Spread", nullptr },
    { "sidechain_spectral_gain", 0x000000, 0.0, 1.0, 0.5, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Sidechain Spectral Gain", nullptr },
    { "sidechain_spectral_density", 0x000000, 0.0, 1.0, 0.5, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Sidechain Spectral Density", nullptr },
    { "sidechain_spectral_resonance", 0x000000, 0.0, 1.0, 0.5, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Sidechain Spectral Resonance", nullptr },
    { "sidechain_spectral_spread", 0x000000, 0.0, 1.0, 0.5, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Sidechain Spectral Spread", nullptr },
    // Spectral Flanger: depth of the notches (50% = 80%) and the comb's phase offset (0 = positive, 50% = negative).
    { "input_spectral_depth", 0x000000, 0.0, 1.0, 0.5, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Input Spectral Depth", nullptr },
    { "input_spectral_phase", 0x000000, 0.0, 1.0, 0.0, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Input Spectral Phase", nullptr },
    { "sidechain_spectral_depth", 0x000000, 0.0, 1.0, 0.5, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Sidechain Spectral Depth", nullptr },
    { "sidechain_spectral_phase", 0x000000, 0.0, 1.0, 0.0, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Sidechain Spectral Phase", nullptr },
    // More vocoder settings: pre-emphasis of the modulator's highs, a gate under the modulator's peak, output level (dB).
    { "input_vocoder_whiten", 0x000000, 0.0, 1.0, 0.5, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Vocoder Whiten", nullptr },
    { "input_vocoder_emphasis", 0x000000, 0.0, 1.0, 0.5, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Vocoder Emphasis", nullptr },
    { "input_vocoder_gate", 0x000000, 0.0, 1.0, 0.0, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Vocoder Gate", nullptr },
    { "input_vocoder_level", 0x000000, -12.0, 24.0, 0.0, 0.0, 1.0,
      ValueDetails::kLinear, false, " dB", "Vocoder Level", nullptr },
    // FFT size of the spectral stage: 256 / 512 / 1024 / 2048. Also its latency in samples, which is
    // reported to the host.
    { "fft_size", 0x000000, 0.0, 7.0, 2.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "FFT Size", strings::kFftSizeNames },
    // Table mode settings of the input lane. Spectral Table: pitch is the lane's spectral position, gain and resonance
    // (depth of the response) are the spectral gain and resonance; mix blends the filtered sound with the dry one.
    // Distort Table: phase shifts the transfer curve, bias adds an offset before it, smooth blurs it, drive pushes
    // the signal into it, the DC filter removes the offset it creates, mix blends with the dry signal.
    // Spectral Table settings. They have parameters of their own (not the drawable modes' position / gain /
    // resonance) so the table menu's knobs and the spectral editor's sliders are separate modulation targets.
    { "input_table_position", 0x000000, 0.0, 1.0, 0.5, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Input Table Pitch", nullptr },
    { "input_table_gain", 0x000000, 0.0, 1.0, 0.5, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Input Table Gain", nullptr },
    { "input_table_resonance", 0x000000, 0.0, 1.0, 0.5, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Input Table Resonance", nullptr },
    { "sidechain_table_position", 0x000000, 0.0, 1.0, 0.5, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Sidechain Table Pitch", nullptr },
    { "sidechain_table_gain", 0x000000, 0.0, 1.0, 0.5, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Sidechain Table Gain", nullptr },
    { "sidechain_table_resonance", 0x000000, 0.0, 1.0, 0.5, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Sidechain Table Resonance", nullptr },
    { "input_spectral_table_mix", 0x000000, 0.0, 1.0, 1.0, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Input Spectral Table Mix", nullptr },
    { "input_distortion_phase", 0x000000, 0.0, 1.0, 0.0, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Input Distortion Phase", nullptr },
    { "input_distortion_bias", 0x000000, -1.0, 1.0, 0.0, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Input Distortion Bias", nullptr },
    { "input_distortion_smooth", 0x000000, 0.0, 1.0, 0.0, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Input Distortion Smooth", nullptr },
    { "input_distortion_drive", 0x000000, 0.0, 1.0, 0.0, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Input Distortion Drive", nullptr },
    { "input_distortion_dc_filter", 0x000000, 0.0, 1.0, 1.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Input Distortion DC Filter", strings::kOffOnNames },
    { "input_distortion_mix", 0x000000, 0.0, 1.0, 1.0, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Input Distortion Mix", nullptr },
    // Table mode settings of the sidechain lane. Spectral Table: pitch is the lane's spectral position, gain and resonance
    // (depth of the response) are the spectral gain and resonance; mix blends the filtered sound with the dry one.
    // Distort Table: phase shifts the transfer curve, bias adds an offset before it, smooth blurs it, drive pushes
    // the signal into it, the DC filter removes the offset it creates, mix blends with the dry signal.
    { "sidechain_spectral_table_mix", 0x000000, 0.0, 1.0, 1.0, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Sidechain Spectral Table Mix", nullptr },
    { "sidechain_distortion_phase", 0x000000, 0.0, 1.0, 0.0, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Sidechain Distortion Phase", nullptr },
    { "sidechain_distortion_bias", 0x000000, -1.0, 1.0, 0.0, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Sidechain Distortion Bias", nullptr },
    { "sidechain_distortion_smooth", 0x000000, 0.0, 1.0, 0.0, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Sidechain Distortion Smooth", nullptr },
    { "sidechain_distortion_drive", 0x000000, 0.0, 1.0, 0.0, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Sidechain Distortion Drive", nullptr },
    { "sidechain_distortion_dc_filter", 0x000000, 0.0, 1.0, 1.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Sidechain Distortion DC Filter", strings::kOffOnNames },
    { "sidechain_distortion_mix", 0x000000, 0.0, 1.0, 1.0, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Sidechain Distortion Mix", nullptr },
    // The Morph effect: the spectral morph and the distortion warp of the lanes as an effect (copies 2..8 are
    // made below). Its spectral modes stop at Time Skew plus Spectral Gate and its warps at Pulse.
    // The rest of the Morph controls: the sliders of the spectral and warp menus and the table settings.
    { "morph_spectral_position", 0x000000, 0.0, 1.0, 0.5, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Morph Spectral Position", nullptr },
    { "morph_spectral_gain", 0x000000, 0.0, 1.0, 0.5, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Morph Spectral Gain", nullptr },
    { "morph_spectral_density", 0x000000, 0.0, 1.0, 0.5, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Morph Spectral Density", nullptr },
    { "morph_spectral_resonance", 0x000000, 0.0, 1.0, 0.5, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Morph Spectral Resonance", nullptr },
    { "morph_spectral_spread", 0x000000, 0.0, 1.0, 0.5, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Morph Spectral Spread", nullptr },
    { "morph_spectral_depth", 0x000000, 0.0, 1.0, 0.5, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Morph Spectral Depth", nullptr },
    { "morph_spectral_phase", 0x000000, 0.0, 1.0, 0.0, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Morph Spectral Phase", nullptr },
    { "morph_spectral_table_mix", 0x000000, 0.0, 1.0, 1.0, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Morph Spectral Table Mix", nullptr },
    { "morph_table_position", 0x000000, 0.0, 1.0, 0.5, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Morph Table Pitch", nullptr },
    { "morph_table_gain", 0x000000, 0.0, 1.0, 0.5, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Morph Table Gain", nullptr },
    { "morph_table_resonance", 0x000000, 0.0, 1.0, 0.5, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Morph Table Resonance", nullptr },
    { "morph_distortion_phase", 0x000000, 0.0, 1.0, 0.0, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Morph Distortion Phase", nullptr },
    { "morph_distortion_bias", 0x000000, -1.0, 1.0, 0.0, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Morph Distortion Bias", nullptr },
    { "morph_distortion_smooth", 0x000000, 0.0, 1.0, 0.0, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Morph Distortion Smooth", nullptr },
    { "morph_distortion_drive", 0x000000, 0.0, 1.0, 0.0, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Morph Distortion Drive", nullptr },
    { "morph_distortion_dc_filter", 0x000000, 0.0, 1.0, 1.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Morph Distortion DC Filter", strings::kOffOnNames },
    { "morph_distortion_mix", 0x000000, 0.0, 1.0, 1.0, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Morph Distortion Mix", nullptr },
    { "morph_on", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Morph Switch", strings::kOffOnNames },
    { "morph_spectral_morph_type", 0x000000, 0.0, 16.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Morph Spectral Mode", strings::kFxSpectralNames },
    { "morph_spectral_morph_amount", 0x000000, 0.0, 1.0, 0.0, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Morph Spectral Morph", nullptr },
    { "morph_random_dice", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Morph Random Dice", nullptr },
    { "morph_random_shuffle", 0x000000, 0.0, 1.0, 0.0, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Morph Random Shuffle", nullptr },
    { "morph_distortion_type", 0x000000, 0.0, 9.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Morph Warp Mode", strings::kWarpNames },
    { "morph_distortion_amount", 0x000000, 0.0, 1.0, 0.0, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Morph Distortion", nullptr },
    { "morph_warp_first", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Morph Warp Before Spectral", strings::kOffOnNames },
    // The effects that came from the Vial bundle: Freq Shifter, Vibrato, Tremolo, Utility and Pitch Shifter.
    { "freq_shifter_on", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Freq Shifter Switch", strings::kOffOnNames },
    { "freq_shifter_shift", 0x000000, -1.0, 1.0, 0.0, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Freq Shifter Shift", nullptr },
    { "freq_shifter_unit", 0x000000, 0.0, 5.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Freq Shifter Unit", strings::kFreqShifterUnitNames },
    { "freq_shifter_frequency", 0x000000, 0.0, 13.0, 7.643856, 0.0, 1.0,
      ValueDetails::kExponential, false, " Hz", "Freq Shifter Range", nullptr },
    { "freq_shifter_period", 0x000000, -13.0, 0.0, -7.643856, 0.0, 1.0,
      ValueDetails::kExponential, false, " secs", "Freq Shifter Range (Seconds)", nullptr },
    { "freq_shifter_tempo", 0x000000, 0.0, 10.0, 4.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Freq Shifter Range (Tempo)", strings::kSyncedFrequencyNames },
    { "freq_shifter_keytrack_transpose", 0x000000, -60.0, 36.0, -12.0, 0.0, 1.0,
      ValueDetails::kLinear, false, " st", "Freq Shifter Range (Keytrack)", nullptr },
    { "freq_shifter_quality", 0x000000, 0.0, 3.0, 1.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Freq Shifter Quality", strings::kFreqShifterQualityNames },
    { "freq_shifter_stereo", 0x000000, -1.0, 1.0, 0.0, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Freq Shifter Stereo", nullptr },
    { "freq_shifter_allpass", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Freq Shifter All-pass", strings::kOffOnNames },
    { "freq_shifter_feedback", 0x000000, 0.0, 1.0, 0.3, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Freq Shifter Feedback", nullptr },
    { "freq_shifter_fb_direction", 0x000000, -1.0, 1.0, 0.0, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Freq Shifter Feedback Direction", nullptr },
    { "freq_shifter_dry_wet", 0x000000, 0.0, 1.0, 0.5, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Freq Shifter Mix", nullptr },
    { "vibrato_on", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Vibrato Switch", strings::kOffOnNames },
    { "vibrato_mod_a", 0x000000, 0.0, 5.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Vibrato Mod Type A", strings::kVibratoModNames },
    { "vibrato_mod_b", 0x000000, 0.0, 5.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Vibrato Mod Type B", strings::kVibratoModNames },
    { "vibrato_rate_a", 0x000000, -3.0, 5.4, 2.321928, 0.0, 1.0,
      ValueDetails::kExponential, false, " Hz", "Vibrato Rate A", nullptr },
    { "vibrato_rate_b", 0x000000, -3.0, 5.4, 2.321928, 0.0, 1.0,
      ValueDetails::kExponential, false, " Hz", "Vibrato Rate B", nullptr },
    { "vibrato_unit_a", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Vibrato Rate A Unit", strings::kRateUnitNames },
    { "vibrato_unit_b", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Vibrato Rate B Unit", strings::kRateUnitNames },
    { "vibrato_tempo_a", 0x000000, 0.0, 10.0, 4.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Vibrato Rate A (Tempo)", strings::kSyncedFrequencyNames },
    { "vibrato_tempo_b", 0x000000, 0.0, 10.0, 4.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Vibrato Rate B (Tempo)", strings::kSyncedFrequencyNames },
    { "vibrato_amount_a", 0x000000, 0.0, 200.0, 25.0, 0.0, 1.0,
      ValueDetails::kLinear, false, " cents", "Vibrato Amount A", nullptr },
    { "vibrato_amount_b", 0x000000, 0.0, 200.0, 0.0, 0.0, 1.0,
      ValueDetails::kLinear, false, " cents", "Vibrato Amount B", nullptr },
    { "tremolo_on", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Tremolo Switch", strings::kOffOnNames },
    { "tremolo_mod_a", 0x000000, 0.0, 5.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Tremolo Mod Type A", strings::kVibratoModNames },
    { "tremolo_mod_b", 0x000000, 0.0, 5.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Tremolo Mod Type B", strings::kVibratoModNames },
    { "tremolo_rate_a", 0x000000, -3.0, 5.4, 2.321928, 0.0, 1.0,
      ValueDetails::kExponential, false, " Hz", "Tremolo Rate A", nullptr },
    { "tremolo_rate_b", 0x000000, -3.0, 5.4, 2.321928, 0.0, 1.0,
      ValueDetails::kExponential, false, " Hz", "Tremolo Rate B", nullptr },
    { "tremolo_unit_a", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Tremolo Rate A Unit", strings::kRateUnitNames },
    { "tremolo_unit_b", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Tremolo Rate B Unit", strings::kRateUnitNames },
    { "tremolo_tempo_a", 0x000000, 0.0, 10.0, 4.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Tremolo Rate A (Tempo)", strings::kSyncedFrequencyNames },
    { "tremolo_tempo_b", 0x000000, 0.0, 10.0, 4.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Tremolo Rate B (Tempo)", strings::kSyncedFrequencyNames },
    { "tremolo_amount_a", 0x000000, 0.0, 1.0, 0.5, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Tremolo Amount A", nullptr },
    { "tremolo_amount_b", 0x000000, 0.0, 1.0, 0.0, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Tremolo Amount B", nullptr },
    { "resonator_on", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Resonator Switch", strings::kOffOnNames },
    { "resonator_style", 0x000000, 0.0, 3.0, 1.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Resonator Style", strings::kResonatorStyleNames },
    { "resonator_keytrack", 0x000000, 0.0, 1.0, 1.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Resonator Key Track", strings::kResonatorKeytrackNames },
    { "resonator_voices", 0x000000, 0.0, 3.0, 2.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Resonator Voices", strings::kResonatorVoiceNames },
    { "resonator_tune", 0x000000, -24.0, 24.0, 0.0, 0.0, 1.0,
      ValueDetails::kLinear, false, " st", "Resonator Tune", nullptr },
    { "resonator_fine", 0x000000, -100.0, 100.0, 0.0, 0.0, 1.0,
      ValueDetails::kLinear, false, " ct", "Resonator Fine", nullptr },
    { "resonator_resonance", 0x000000, 0.0, 1.0, 0.72, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Resonator Resonance", nullptr },
    { "resonator_damping", 0x000000, 8.0, 136.0, 100.0, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Resonator Damping", nullptr },
    { "resonator_stretch", 0x000000, -1.0, 1.0, 0.1, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Resonator Stretch", nullptr },
    { "resonator_color", 0x000000, -1.0, 1.0, 0.0, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Resonator Color", nullptr },
    { "resonator_mix", 0x000000, 0.0, 1.0, 0.65, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Resonator Mix", nullptr },
    { "resonator_slide", 0x000000, 0.0, 1.0, 0.4, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Resonator Slide Amount", nullptr },
    { "resonator_pressure", 0x000000, 0.0, 1.0, 0.3, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Resonator Pressure Amount", nullptr },
    { "resonator_slide_target", 0x000000, 0.0, 2.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Resonator Slide Destination", strings::kResonatorSlideTargetNames },
    { "resonator_pressure_target", 0x000000, 0.0, 2.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Resonator Pressure Destination", strings::kResonatorPressureTargetNames },
    { "resonator_ref_pitch", 0x000000, 392.0, 494.0, 440.0, 0.0, 1.0,
      ValueDetails::kLinear, false, " Hz", "Resonator A4 Reference", nullptr },
    { "resonator_bend_range", 0x000000, 0.0, 96.0, 48.0, 0.0, 1.0,
      ValueDetails::kLinear, false, " st", "Resonator Bend Range", nullptr },
    { "resonator_glide", 0x000000, 0.0, 1.0, 0.0, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Resonator Glide", nullptr },
    { "resonator_tuning", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Resonator Tuning", strings::kResonatorTuningNames },
    { "resonator_mpe", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Resonator MPE", strings::kResonatorMpeNames },
#include "../generated/vial_effects/effect_params.inc"
    { "utility_on", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Utility Switch", strings::kOffOnNames },
    { "utility_gain", 0x000000, -30.0, 30.0, 0.0, 0.0, 1.0,
      ValueDetails::kLinear, false, " dB", "Utility Gain", nullptr },
    { "utility_pan", 0x000000, -1.0, 1.0, 0.0, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Utility Pan", nullptr },
    { "utility_spread", 0x000000, 0.0, 2.0, 1.0, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Utility Spread", nullptr },
    { "utility_haas", 0x000000, -20.0, 20.0, 0.0, 0.0, 1.0,
      ValueDetails::kLinear, false, " ms", "Utility Haas", nullptr },
    { "utility_mono_frequency", 0x000000, 4.321928, 8.965784, 6.906891, 0.0, 1.0,
      ValueDetails::kExponential, false, " Hz", "Utility Mono Bass Frequency", nullptr },
    { "utility_invert_left", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Utility Polarity Invert Left", strings::kOffOnNames },
    { "utility_invert_right", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Utility Polarity Invert Right", strings::kOffOnNames },
    { "utility_swap", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Utility Swap L/R", strings::kOffOnNames },
    { "utility_dc_filter", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Utility DC Filter", strings::kOffOnNames },
    { "utility_mono_bass", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Utility Mono Bass", strings::kOffOnNames },
    { "pitch_shifter_on", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Pitch Shifter Switch", strings::kOffOnNames },
    { "pitch_shifter_mode", 0x000000, 0.0, 3.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Pitch Shifter Mode", strings::kPitchShifterModeNames },
    { "pitch_shifter_compensation", 0x000000, 0.0, 2.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Pitch Shifter Compensation", strings::kPitchShifterCompensationNames },
    { "pitch_shifter_pitch", 0x000000, -24.0, 24.0, 0.0, 0.0, 1.0,
      ValueDetails::kLinear, false, " st", "Pitch Shifter Pitch", nullptr },
    { "pitch_shifter_grain", 0x000000, 5.0, 200.0, 40.0, 0.0, 1.0,
      ValueDetails::kLinear, false, " ms", "Pitch Shifter Grain Size", nullptr },
    { "pitch_shifter_resolution", 0x000000, 0.0, 1.0, 0.5, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Pitch Shifter Resolution", nullptr },
    { "pitch_shifter_formant_control", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Pitch Shifter Formant Control", strings::kOffOnNames },
    { "pitch_shifter_formant", 0x000000, -24.0, 24.0, 0.0, 0.0, 1.0,
      ValueDetails::kLinear, false, " st", "Pitch Shifter Formant", nullptr },
    { "pitch_shifter_dry_wet", 0x000000, 0.0, 1.0, 1.0, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Pitch Shifter Mix", nullptr },
    { "input_on", 0x000000, 0.0, 1.0, 1.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Input Switch", strings::kOffOnNames },
    { "input_level", 0x000000, 0.0, 1.41421356237, 1.0, 0.0, 1.0,
      ValueDetails::kQuadratic, false, "", "Input Level", nullptr },
    { "input_pan", 0x000000, -1.0, 1.0, 0.0, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Input Pan", nullptr },
    { "sidechain_on", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Sidechain Switch", strings::kOffOnNames },
    { "sidechain_level", 0x000000, 0.0, 1.41421356237, 1.0, 0.0, 1.0,
      ValueDetails::kQuadratic, false, "", "Sidechain Level", nullptr },
    { "sidechain_pan", 0x000000, -1.0, 1.0, 0.0, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Sidechain Pan", nullptr },
#endif
    { "phaser_on", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Phaser Switch", strings::kOffOnNames },
    { "phaser_dry_wet", 0x000000, 0.0, 1.0, 1.0, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Phaser Mix", nullptr },
    { "phaser_feedback", 0x000000, 0.0, 1.0, 0.5, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Phaser Feedback", nullptr },
    { "phaser_frequency", 0x000000, -5.0, 2.0, -3.0, 0.0, 1.0,
      ValueDetails::kExponential, true, " secs", "Phaser Frequency", nullptr },
    { "phaser_sync", 0x000000, 0.0, kEffectSyncMax, 1.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Phaser Sync",strings::kFrequencySyncNames },
    { "phaser_tempo", 0x000000, 0.0, 10.0, 3.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Phaser Tempo", strings::kSyncedFrequencyNames },
    { "phaser_keytrack_transpose", 0x000000, -60.0, 36.0, -12.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Phaser Keytrack Transpose", nullptr },
    { "phaser_keytrack_tune", 0x000000, -1.0, 1.0, 0.0, 0.0, 100.0,
      ValueDetails::kLinear, false, "", "Phaser Keytrack Tune", nullptr },
    { "phaser_center", 0x000000, 8.0, 136.0, 80.0, 0.0, 1.0,
      ValueDetails::kLinear, false, " semitones", "Phaser Center", nullptr },
    { "phaser_blend", 0x000509, 0.0, 2.0, 1.0, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Phaser Blend", nullptr },
    { "phaser_mod_depth", 0x000000, 0.0, 48.0, 24.0, 0.0, 1.0,
      ValueDetails::kLinear, false, " semitones", "Phaser Mod Depth", nullptr },
    { "phaser_phase_offset", 0x000000, 0, 1.0, 0.33333333, 0.0, kDegreesPerCycle,
      ValueDetails::kLinear, false, "", "Phaser Phase Offset", nullptr },
    { "flanger_on", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Flanger Switch", strings::kOffOnNames },
    { "flanger_dry_wet", 0x000000, 0.0, 0.5, 0.5, 0.0, 200.0,
      ValueDetails::kLinear, false, "%", "Flanger Mix", nullptr },
    { "flanger_feedback", 0x000000, -1.0, 1.0, 0.5, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Flanger Feedback", nullptr },
    { "flanger_frequency", 0x000000, -5.0, 2.0, 2.0, 0.0, 1.0,
      ValueDetails::kExponential, true, " secs", "Flanger Frequency", nullptr },
    { "flanger_sync", 0x000000, 0.0, kEffectSyncMax, 1.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Flanger Sync", strings::kFrequencySyncNames },
    { "flanger_tempo", 0x000000, 0.0, 10.0, 4.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Flanger Tempo", strings::kSyncedFrequencyNames },
    { "flanger_keytrack_transpose", 0x000000, -60.0, 36.0, -12.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Flanger Keytrack Transpose", nullptr },
    { "flanger_keytrack_tune", 0x000000, -1.0, 1.0, 0.0, 0.0, 100.0,
      ValueDetails::kLinear, false, "", "Flanger Keytrack Tune", nullptr },
    { "flanger_center", 0x000505, 8.0, 136.0, 64.0, 0.0, 1.0,
      ValueDetails::kLinear, false, " semitones", "Flanger Center", nullptr },
    { "flanger_mod_depth", 0x000000, 0.0, 1.0, 0.5, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Flanger Mod Depth", nullptr },
    { "flanger_phase_offset", 0x000000, 0, 1.0, 0.33333333, 0.0, kDegreesPerCycle,
      ValueDetails::kLinear, false, "", "Flanger Phase Offset", nullptr },
    { "chorus_on", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Chorus Switch", strings::kOffOnNames },
    { "chorus_dry_wet", 0x000000, 0.0, 1.0, 0.5, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Chorus Mix", nullptr },
    { "chorus_feedback", 0x000000, -0.95, 0.95, 0.4, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Chorus Feedback", nullptr },
    { "chorus_cutoff", 0x000000, 8.0, 136.0, 60.0, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Chorus Filter Cutoff", nullptr },
    { "chorus_spread", 0x000607, 0.0, 1.0, 1.0, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Chorus Filter Spread", nullptr },
    { "chorus_voices", 0x000508, 1.0, 4.0, 4.0, 0.0, 4.0,
      ValueDetails::kIndexed, false, "", "Chorus Voices", nullptr },
    { "chorus_frequency", 0x000000, -6.0, 3.0, -3.0, 0.0, 1.0,
      ValueDetails::kExponential, true, " secs", "Chorus Frequency", nullptr },
    { "chorus_sync", 0x000000, 0.0, kEffectSyncMax, 1.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Chorus Sync", strings::kFrequencySyncNames },
    { "chorus_tempo", 0x000000, 0.0, 10.0, 4.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Chorus Tempo", strings::kSyncedFrequencyNames },
    { "chorus_keytrack_transpose", 0x000000, -60.0, 36.0, -12.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Chorus Keytrack Transpose", nullptr },
    { "chorus_keytrack_tune", 0x000000, -1.0, 1.0, 0.0, 0.0, 100.0,
      ValueDetails::kLinear, false, "", "Chorus Keytrack Tune", nullptr },
    { "chorus_mod_depth", 0x000000, 0.0, 1.0, 0.5, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Chorus Mod Depth", nullptr },
    { "chorus_delay_1", 0x000000, -10.0, -5.64386, -9.0, 0.0, 1000.0,
      ValueDetails::kExponential, false, "ms", "Chorus Delay 1", nullptr },
    { "chorus_delay_2", 0x000000, -10.0, -5.64386, -7.0, 0.0, 1000.0,
      ValueDetails::kExponential, false, " ms", "Chorus Delay 2", nullptr },
    { "compressor_on", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Compressor Switch", strings::kOffOnNames },
    { "compressor_low_upper_threshold", 0x000000, -80.0, 0.0, -28.0, 0.0, 1.0,
      ValueDetails::kLinear, false, " dB", "Low Upper Threshold", nullptr },
    { "compressor_band_upper_threshold", 0x000000, -80.0, 0.0, -25.0, 0.0, 1.0,
      ValueDetails::kLinear, false, " dB", "Band Upper Threshold", nullptr },
    { "compressor_high_upper_threshold", 0x000000, -80.0, 0.0, -30.0, 0.0, 1.0,
      ValueDetails::kLinear, false, " dB", "High Upper Threshold", nullptr },
    { "compressor_low_lower_threshold", 0x000000, -80.0, 0.0, -35.0, 0.0, 1.0,
      ValueDetails::kLinear, false, " dB", "Low Lower Threshold", nullptr },
    { "compressor_band_lower_threshold", 0x000000, -80.0, 0.0, -36.0, 0.0, 1.0,
      ValueDetails::kLinear, false, " dB", "Band Lower Threshold", nullptr },
    { "compressor_high_lower_threshold", 0x000000, -80.0, 0.0, -35.0, 0.0, 1.0,
      ValueDetails::kLinear, false, " dB", "High Lower Threshold", nullptr },
    { "compressor_low_upper_ratio", 0x000000, 0.0, 1.0, 0.9, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Low Upper Ratio", nullptr },
    { "compressor_band_upper_ratio", 0x000000, 0.0, 1.0, 0.857, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Band Upper Ratio", nullptr },
    { "compressor_high_upper_ratio", 0x000000, 0.0, 1.0, 1.0, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "High Upper Ratio", nullptr },
    { "compressor_low_lower_ratio", 0x000000, -1.0, 1.0, 0.8, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Low Lower Ratio", nullptr },
    { "compressor_band_lower_ratio", 0x000000, -1.0, 1.0, 0.8, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Band Lower Ratio", nullptr },
    { "compressor_high_lower_ratio", 0x000000, -1.0, 1.0, 0.8, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "High Lower Ratio", nullptr },
    { "compressor_low_gain", 0x000000, -30.0, 30.0, 16.3, 0.0, 1.0,
      ValueDetails::kLinear, false, " dB", "Compressor Low Gain", nullptr },
    { "compressor_band_gain", 0x000000, -30.0, 30.0, 11.7, 0.0, 1.0,
      ValueDetails::kLinear, false, " dB", "Compressor Band Gain", nullptr },
    { "compressor_high_gain", 0x000000, -30.0, 30.0, 16.3, 0.0, 1.0,
      ValueDetails::kLinear, false, " dB", "Compressor High Gain", nullptr },
    { "compressor_attack", 0x000000, 0.0, 1.0, 0.5, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Compressor Attack", nullptr },
    { "compressor_release", 0x000000, 0.0, 1.0, 0.5, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Compressor Release", nullptr },
    { "compressor_enabled_bands", 0x000000, 0.0, vital::MultibandCompressor::kNumBandOptions - 1, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Compressor Enabled Bands", strings::kCompressorBandNames },
    { "compressor_mix", 0x000602, 0.0, 1.0, 1.0, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Compressor Mix", nullptr },
    { "compressor_low_band_unused", 0x000000, 0.0, 1.0, 1.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Compressor Unused", nullptr },
    { "eq_on", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "EQ Switch", strings::kOffOnNames },
    { "eq_low_mode", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "EQ Low Mode", strings::kEqLowModeNames },
    { "eq_low_cutoff", 0x000000, 8.0, 136.0, 40.0, 0.0, 1.0,
      ValueDetails::kLinear, false, " semitones", "EQ Low Cutoff", nullptr },
    { "eq_low_gain", 0x000000, DigitalSvf::kMinGain, DigitalSvf::kMaxGain, 0.0, 0.0, 1.0,
      ValueDetails::kLinear, false, " dB", "EQ Low Gain", nullptr },
    { "eq_low_resonance", 0x000000, 0.0, 1.0, 0.3163, 0.0, 100.0,
      ValueDetails::kQuadratic, false, "%", "EQ Low Resonance", nullptr },
    { "eq_band_mode", 0x000506, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "EQ Band Mode", strings::kEqBandModeNames },
    { "eq_band_cutoff", 0x000000, 8.0, 136.0, 80.0, 0.0, 1.0,
      ValueDetails::kLinear, false, " semitones", "EQ Band Cutoff", nullptr },
    { "eq_band_gain", 0x000000, DigitalSvf::kMinGain, DigitalSvf::kMaxGain, 0.0, 0.0, 1.0,
      ValueDetails::kLinear, false, " dB", "EQ Band Gain", nullptr },
    { "eq_band_resonance", 0x000000, 0.0, 1.0, 0.4473, 0.0, 100.0,
      ValueDetails::kQuadratic, false, "", "EQ Band Resonance", nullptr },
    { "eq_high_mode", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "EQ High Mode", strings::kEqHighModeNames },
    { "eq_high_cutoff", 0x000000, 8.0, 136.0, 100.0, 0.0, 1.0,
      ValueDetails::kLinear, false, " semitones", "EQ High Cutoff", nullptr },
    { "eq_high_gain", 0x000000, DigitalSvf::kMinGain, DigitalSvf::kMaxGain, 0.0, 0.0, 1.0,
      ValueDetails::kLinear, false, " dB", "EQ High Gain", nullptr },
    { "eq_high_resonance", 0x000000, 0.0, 1.0, 0.3163, 0.0, 100.0,
      ValueDetails::kQuadratic, false, "", "EQ High Resonance", nullptr },
    { "effect_chain_order", 0x000000, 0.0, 3628799.0 /* 10! - 1: the legacy order of the effects, as saved by older presets */, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Effect Chain Order", nullptr },
    { "voice_priority", 0x000000, 0.0, VoiceHandler::kNumVoicePriorities - 1, VoiceHandler::kRoundRobin, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Voice Priority", strings::kVoicePriorityNames },
    { "voice_override", 0x000700, 0.0, VoiceHandler::kNumVoiceOverrides - 1, VoiceHandler::kKill, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Voice Override", strings::kVoiceOverrideNames },
#if VITAL_FX
    // FX build: 2x by default.
    { "oversampling", 0x000000, 0.0, 3.0, 1.0, 0.0, 1.0,
#else
    { "oversampling", 0x000000, 0.0, 3.0, 1.0, 0.0, 1.0,
#endif
      ValueDetails::kIndexed, false, "", "Oversampling", strings::kOversamplingNames },
    { "pitch_wheel", 0x000400, -1.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Pitch Wheel", nullptr },
    { "mod_wheel", 0x000400, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Mod Wheel", nullptr },
    { "mpe_enabled", 0x000501, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "MPE Enabled", strings::kOffOnNames },
    { "view_spectrogram", 0x000803, 0.0, 2.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "View Spectrogram", strings::kOffOnNames },
  };

  const ValueDetails ValueDetailsLookup::env_parameter_list[] = {
    { "delay", 0x000503, 0.0, 1.4142135624, 0.0, 0.0, 1.0,
      ValueDetails::kQuartic, false, " secs", "Delay", nullptr },
    { "attack", 0x000000, 0.0, 2.37842, 0.1495, 0.0, 1.0,
      ValueDetails::kQuartic, false, " secs", "Attack", nullptr },
    { "hold", 0x000504, 0.0, 1.4142135624, 0.0, 0.0, 1.0,
      ValueDetails::kQuartic, false, " secs", "Hold", nullptr },
    { "decay", 0x000000, 0.0, 2.37842, 1.0, 0.0, 1.0,
      ValueDetails::kQuartic, false, " secs", "Decay", nullptr },
    { "release", 0x000000, 0.0, 2.37842, 0.5476, 0.0, 1.0,
      ValueDetails::kQuartic, false, " secs", "Release", nullptr },
    { "attack_power", 0x000000, -20.0, 20.0, 0.0f, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Attack Power", nullptr },
    { "decay_power", 0x000000, -20.0, 20.0, -2.0f, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Decay Power", nullptr },
    { "release_power", 0x000000, -20.0, 20.0, -2.0f, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Release Power", nullptr },
    { "sustain", 0x000000, 0.0, 1.0, 1.0, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Sustain", nullptr },
  };

  const ValueDetails ValueDetailsLookup::lfo_parameter_list[] = {
    { "phase", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Phase", nullptr },
    { "sync_type", 0x000000, 0.0, SynthLfo::kNumSyncTypes - 1, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Sync Type", strings::kSyncNames },
    { "frequency", 0x000000, -7.0, 9.0, 1.0, 0.0, 1.0,
      ValueDetails::kExponential, true, " secs", "Frequency", nullptr },
    { "sync", 0x000000, 0.0, SynthLfo::kNumSyncOptions - 1, 1.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Sync", strings::kFrequencySyncNames },
    { "tempo", 0x000000, 0.0, 12.0, 7.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Tempo", strings::kSyncedFrequencyNames },
    { "fade_time", 0x000000, 0.0, 8.0, 0.0, 0.0, 1.0,
      ValueDetails::kLinear, false, " secs", "Fade In", nullptr },
    { "smooth_mode", 0x000801, 0.0, 1.0, 1.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Smooth Mode", strings::kOffOnNames },
    { "smooth_time", 0x000801, -10.0, 4.0, -7.5, 0.0, 1.0,
      ValueDetails::kExponential, false, " secs", "Smooth Time", nullptr },
    { "delay_time", 0x000000, 0.0, 4.0, 0.0, 0.0, 1.0,
      ValueDetails::kLinear, false, " secs", "Delay", nullptr },
    { "stereo", 0x000406, -0.5, 0.5, 0.0, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Stereo", nullptr },
    { "keytrack_transpose", 0x000704, -60.0, 36.0, -12.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Transpose", nullptr },
    { "keytrack_tune", 0x000704, -1.0, 1.0, 0.0, 0.0, 100.0,
      ValueDetails::kLinear, false, "", "Tune", nullptr },
  };

  const ValueDetails ValueDetailsLookup::random_lfo_parameter_list[] = {
    { "style", 0x000401, 0.0, RandomLfo::kNumStyles - 1, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Style", strings::kRandomNames },
    { "frequency", 0x000401, -7.0, 9.0, 1.0, 0.0, 1.0,
      ValueDetails::kExponential, true, " secs", "Frequency", nullptr },
    { "sync", 0x000401, 0.0, SynthLfo::kNumSyncOptions - 1, 1.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Sync", strings::kFrequencySyncNames },
    { "tempo", 0x000401, 0.0, 12.0, 8.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Tempo", strings::kSyncedFrequencyNames },
    { "stereo", 0x000401, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Stereo", strings::kOffOnNames },
    { "sync_type", 0x000600, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Sync Type", strings::kOffOnNames },
    { "keytrack_transpose", 0x000704, -60.0, 36.0, -12.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Transpose", nullptr },
    { "keytrack_tune", 0x000704, -1.0, 1.0, 0.0, 0.0, 100.0,
      ValueDetails::kLinear, false, "", "Tune", nullptr },
  };

  const ValueDetails ValueDetailsLookup::filter_parameter_list[] = {
    { "mix", 0x000000, 0.0f, 1.0f, 1.0f, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Mix", nullptr },
    { "cutoff", 0x000000, 8.0, 136.0, 60.0, -60.0, 1.0,
      ValueDetails::kLinear, false, " semitones", "Cutoff", nullptr },
    { "resonance", 0x000000, 0.0, 1.0, 0.5, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Resonance", nullptr },
    { "drive", 0x000000, 0.0, 20.0, 0.0, 0.0, 1.0,
      ValueDetails::kLinear, false, "dB", "Drive", nullptr },
    { "blend", 0x000000, 0.0, 2.0, 0.0, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Blend", nullptr },
    { "style", 0x000000, 0.0, 9.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Style", strings::kFilterStyleNames },
    { "model", 0x000000, 0.0, kNumFilterModels - 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Model", strings::kFilterModelNames },
    { "on", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Switch", strings::kOffOnNames },
    { "blend_transpose", 0x000000, 0.0, 84.0, 42.0, 0.0, 1.0,
      ValueDetails::kLinear, false, " semitones", "Comb Blend Offset", nullptr },
    { "keytrack", 0x000000, -1.0, 1.0, 0.0, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Key Track", nullptr },
    { "formant_x", 0x000000, 0.0, 1.0, 0.5, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Formant X", nullptr },
    { "formant_y", 0x000000, 0.0, 1.0, 0.5, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Formant Y", nullptr },
    { "formant_transpose", 0x000000, -12.0, 12.0, 0.0, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Formant Transpose", nullptr },
    { "formant_resonance", 0x000000, 0.3, 1.0, 0.85, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Formant Resonance", nullptr },
    { "formant_spread", 0x000707, -1.0, 1.0, 0.0, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Formant Spread", nullptr },
    { "osc1_input", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "OSC 1 Input", strings::kOffOnNames },
    { "osc2_input", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "OSC 2 Input", strings::kOffOnNames },
    { "osc3_input", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "OSC 3 Input", strings::kOffOnNames },
    { "sample_input", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "SAMPLE Input", strings::kOffOnNames },
    { "filter_input", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "FILTER Input", strings::kOffOnNames },
  };

  const ValueDetails ValueDetailsLookup::osc_parameter_list[] = {
    { "on", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Switch", strings::kOffOnNames },
    { "transpose", 0x000000, -48.0, 48.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Transpose", nullptr },
    { "transpose_quantize", 0x000000, 0.0, 8191.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Transpose Quantize", nullptr },
    { "tune", 0x000000, -1.0, 1.0, 0.0, 0.0, 100.0,
      ValueDetails::kLinear, false, "", "Tune", nullptr },
    { "pan", 0x000000, -1.0, 1.0, 0.0, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Pan", nullptr },
    { "stack_style", 0x000000, 0.0, SynthOscillator::kNumUnisonStackTypes - 1, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Stack Style", strings::kUnisonStackNames },
    { "unison_detune", 0x000000, 0.0, 10.0, 4.472135955, 0.0, 1.0,
      ValueDetails::kQuadratic, false, "%", "Unison Detune", nullptr },
    { "unison_voices", 0x000000, 1.0, 16.0, 1.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "v", "Unison Voices", nullptr },
    { "unison_blend", 0x000000, 0.0, 1.0, 0.8, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Blend", nullptr },
    { "detune_power", 0x000000, -5.0, 5.0, 1.5, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Detune Power", nullptr },
    { "detune_range", 0x000000, 0.0, 48.0, 2.0, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Detune Range", nullptr },
    { "level", 0x000000, 0.0, 1.0, 0.70710678119, 0.0, 1.0,
      ValueDetails::kQuadratic, false, "", "Level", nullptr },
    { "midi_track", 0x000000, 0.0, 1.0, 1.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Midi Track", strings::kOffOnNames },
    { "smooth_interpolation", 0x000000, 0.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Smooth Interpolation", strings::kOffOnNames },
    { "spectral_unison", 0x000500, 0.0, 1.0, 1.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Spectral Unison", strings::kOffOnNames },
    { "wave_frame", 0x000000, 0.0, kNumOscillatorWaveFrames - 1, 0.0, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Wave Frame", nullptr },
    { "frame_spread", 0x000000, -kNumOscillatorWaveFrames / 2, kNumOscillatorWaveFrames / 2, 0.0, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Unison Frame Spread", nullptr },
    { "stereo_spread", 0x000000, 0.0, 1.0, 1.0, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Stereo Spread", nullptr },
    { "phase", 0x000000, 0.0, 1.0, 0.5, 0.0, 360.0,
      ValueDetails::kLinear, false, "", "Phase", nullptr },
    { "distortion_phase", 0x000000, 0.0, 1.0, 0.5, 0.0, 360.0,
      ValueDetails::kLinear, false, "", "Distortion Phase", nullptr },
    { "random_phase", 0x000000, 0.0, 1.0, 1.0, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Phase Randomization", nullptr },
    { "distortion_type", 0x000000, 0.0, SynthOscillator::kNumDistortionTypes - 1, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Distortion Type", strings::kPhaseDistortionNames },
    { "distortion_amount", 0x000000, 0.0, 1.0, 0.5, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Distortion Amount", nullptr },
    { "distortion_spread", 0x000000, -0.5, 0.5, 0.0, 0.0, 200.0,
      ValueDetails::kLinear, false, "%", "Distortion Spread", nullptr },
    { "spectral_morph_type", 0x000407, 0.0, SynthOscillator::kNumSpectralMorphTypes - 1, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Frequency Morph Type", strings::kSpectralMorphNames },
    { "spectral_morph_amount", 0x000407, 0.0, 1.0, 0.5, 0.0, 100.0,
      ValueDetails::kLinear, false, "%", "Frequency Morph Amount", nullptr },
    { "spectral_morph_spread", 0x000407, -0.5, 0.5, 0.0, 0.0, 200.0,
      ValueDetails::kLinear, false, "%", "Frequency Morph Spread", nullptr },
    { "destination", 0x000500, 0.0, constants::kNumSourceDestinations + constants::kNumEffects, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Destination", strings::kDestinationNames },
    { "view_2d", 0x000402, 0.0, 2.0, 1.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "View 2D", strings::kOffOnNames },
  };

  const ValueDetails ValueDetailsLookup::mod_parameter_list[] = {
    { "amount", 0x000000, -1.0, 1.0, 0.0, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Amount", nullptr },
    { "power", 0x000000, -10.0, 10.0, 0.0, 0.0, 1.0,
      ValueDetails::kLinear, false, "", "Power", nullptr },
    { "bipolar", 0x000000, 0.0, 1.0f, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Bipolar", strings::kOffOnNames },
    { "stereo", 0x000000, 0.0, 1.0f, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Stereo", strings::kOffOnNames },
    { "bypass", 0x000000, 0.0, 1.0f, 0.0, 0.0, 1.0,
      ValueDetails::kIndexed, false, "", "Bypass", strings::kOffOnNames }
  };

  ValueDetailsLookup::ValueDetailsLookup() {
    static constexpr int kNumOscillatorsOld = 2;
    static constexpr int kNewOscillatorVersion = 0x000500;
    static constexpr int kOldMaxModulations = 32;
    static constexpr int kNewModulationVersion = 0x000601;

    int num_parameters = sizeof(parameter_list) / sizeof(ValueDetails);
    for (int i = 0; i < num_parameters; ++i) {
      details_lookup_[parameter_list[i].name] = parameter_list[i];
      details_list_.push_back(&parameter_list[i]);

      VITAL_ASSERT(parameter_list[i].default_value <= parameter_list[i].max);
      VITAL_ASSERT(parameter_list[i].default_value >= parameter_list[i].min);
    }

    int num_env_parameters = sizeof(env_parameter_list) / sizeof(ValueDetails);
    for (int env = 0; env < kNumEnvelopes; ++env)
      addParameterGroup(env_parameter_list, num_env_parameters, env, kEnvIdPrefix, kEnvNamePrefix);

    int num_lfo_parameters = sizeof(lfo_parameter_list) / sizeof(ValueDetails);
    for (int lfo = 0; lfo < kNumLfos; ++lfo)
      addParameterGroup(lfo_parameter_list, num_lfo_parameters, lfo, kLfoIdPrefix, kLfoNamePrefix);

    int num_random_lfo_parameters = sizeof(random_lfo_parameter_list) / sizeof(ValueDetails);
    for (int lfo = 0; lfo < kNumRandomLfos; ++lfo)
      addParameterGroup(random_lfo_parameter_list, num_random_lfo_parameters, lfo, kRandomIdPrefix, kRandomNamePrefix);

    int num_osc_parameters = sizeof(osc_parameter_list) / sizeof(ValueDetails);
    for (int osc = 0; osc < kNumOscillatorsOld; ++osc)
      addParameterGroup(osc_parameter_list, num_osc_parameters, osc, kOscIdPrefix, kOscNamePrefix);
    for (int osc = kNumOscillatorsOld; osc < kNumOscillators; ++osc) {
      addParameterGroup(osc_parameter_list, num_osc_parameters, osc, kOscIdPrefix,
                        kOscNamePrefix, kNewOscillatorVersion);
    }

    int num_filter_parameters = sizeof(filter_parameter_list) / sizeof(ValueDetails);
    for (int filter = 0; filter < kNumFilters; ++filter)
      addParameterGroup(filter_parameter_list, num_filter_parameters, filter, kFilterIdPrefix, kFilterNamePrefix);

    addParameterGroup(filter_parameter_list, num_filter_parameters, "fx", kFilterIdPrefix, kFilterNamePrefix);

    int num_mod_parameters = sizeof(mod_parameter_list) / sizeof(ValueDetails);
    for (int modulation = 0; modulation < kOldMaxModulations; ++modulation) {
      addParameterGroup(mod_parameter_list, num_mod_parameters, modulation,
                        kModulationIdPrefix, kModulationNamePrefix);
    }
    for (int modulation = kOldMaxModulations; modulation < kMaxModulationConnections; ++modulation) {
      addParameterGroup(mod_parameter_list, num_mod_parameters, modulation,
        kModulationIdPrefix, kModulationNamePrefix, kNewModulationVersion);
    }

#if VITAL_FX
    // More copies of every effect: the same parameters under the names "<effect>_<n>_<parameter>".
    {
      static const char* kEffectIds[] = { "chorus", "compressor", "delay", "distortion", "eq", "filter_fx",
                                          "flanger", "phaser", "reverb", "morph", "pitch_shifter",
                                          "utility", "freq_shifter", "vibrato", "tremolo", "resonator",
#include "../generated/vial_effects/effect_ids.inc"
                                          };
      static const char* kEffectTitles[] = { "Chorus", "Compressor", "Delay", "Distortion", "EQ", "Filter fx",
                                             "Flanger", "Phaser", "Reverb", "Morph", "Pitch Shifter",
                                             "Utility", "Freq Shifter", "Vibrato", "Tremolo", "Resonator",
#include "../generated/vial_effects/effect_names.inc"
                                             };
      // Effect packs: the generic pack effects (packfx0..) take the name, range, scale and default of the parameters of
      // the pack that sits in that slot. Done before the copies are made, so every instance gets them.
      {
        vial_packs::Registry& packs = vial_packs::Registry::get();
        // Only manifests are read here (this runs during static initialization); libraries are opened later.
        if (packs.generation() == 0)
          packs.scan(vial_packs::defaultFolders(), "vialfx", VIALFX_PACK_HOST_VERSION);
        for (int slot = 0; slot < vial_packs::kPoolSize; ++slot) {
          const vial_packs::Pack* pack = packs.slot(slot);
          if (!pack)
            continue;
          const std::string prefix = "packfx" + std::to_string(slot);
          for (size_t i = 0; i < pack->params.size(); ++i) {
            const vial_packs::Param& p = pack->params[i];
            auto found = details_lookup_.find(prefix + "_p" + std::to_string(i));
            if (found == details_lookup_.end())
              continue;
            ValueDetails& d = found->second;
            d.min = p.min;
            d.max = p.max;
            d.default_value = p.default_value;
            d.display_multiply = p.display_multiply;
            d.post_offset = p.post_offset;
            d.display_units = p.units;
            d.display_name = pack->name + " " + p.display;
            d.local_description = d.display_name;
            static const std::map<std::string, ValueDetails::ValueScale> kScales = {
              { "kIndexed", ValueDetails::kIndexed }, { "kLinear", ValueDetails::kLinear },
              { "kQuadratic", ValueDetails::kQuadratic }, { "kCubic", ValueDetails::kCubic },
              { "kQuartic", ValueDetails::kQuartic }, { "kSquareRoot", ValueDetails::kSquareRoot },
              { "kExponential", ValueDetails::kExponential } };
            auto scale = kScales.find(p.scale);
            d.value_scale = scale != kScales.end() ? scale->second : ValueDetails::kLinear;
          }
        }
      }

      for (int e = 0; e < static_cast<int>(sizeof(kEffectIds) / sizeof(kEffectIds[0])); ++e) {
        std::string id = kEffectIds[e];
        std::string title = kEffectTitles[e];
        std::string start = id + "_";
        std::vector<ValueDetails> originals;
        for (auto& entry : details_lookup_) {
          if (entry.first.compare(0, start.size(), start) == 0)
            originals.push_back(entry.second);
        }

        for (int copy = 2; copy <= kMaxEffectInstances; ++copy) {
          for (ValueDetails details : originals) {
            std::string rest = details.name.substr(start.size());
            details.name = start + std::to_string(copy) + "_" + rest;
            if (details.display_name.compare(0, title.size(), title) == 0)
              details.display_name = title + " " + std::to_string(copy) + details.display_name.substr(title.size());
            else
              details.display_name += " " + std::to_string(copy);
            details_lookup_[details.name] = details;
            details_list_.push_back(&details_lookup_[details.name]);
          }
        }
      }
    }

    // FX Bins and Parallel Splits: controls of the containers that group effects in the chain.
    {
      auto add = [this](const std::string& name, mono_float min, mono_float max, mono_float default_value,
                        mono_float display_multiply, ValueDetails::ValueScale scale, const std::string& units,
                        const std::string& display_name, const std::string* lookup) {
        ValueDetails details;
        details.name = name;
        details.min = min;
        details.max = max;
        details.default_value = default_value;
        details.display_multiply = display_multiply;
        details.value_scale = scale;
        details.display_units = units;
        details.display_name = display_name;
        details.local_description = display_name;
        details.string_lookup = lookup;
        details_lookup_[name] = details;
        details_list_.push_back(&details_lookup_[name]);
      };

      for (int bin = 1; bin <= kMaxFxBins; ++bin) {
        std::string id = "fx_bin_" + std::to_string(bin);
        std::string title = "FX Bin " + std::to_string(bin);
        add(id + "_on", 0.0, 1.0, 1.0, 1.0, ValueDetails::kIndexed, "", title + " Switch", strings::kOffOnNames);
        add(id + "_mix", 0.0, 1.0, 1.0, 100.0, ValueDetails::kLinear, "%", title + " Mix", nullptr);
      }

      for (int split = 1; split <= kMaxParallelSplits; ++split) {
        std::string id = "psplit_" + std::to_string(split);
        std::string title = "Parallel Split " + std::to_string(split);
        add(id + "_on", 0.0, 1.0, 1.0, 1.0, ValueDetails::kIndexed, "", title + " Switch", strings::kOffOnNames);
        add(id + "_mix", 0.0, 1.0, 1.0, 100.0, ValueDetails::kLinear, "%", title + " Mix", nullptr);
        for (int branch = 1; branch <= kMaxParallelBranches; ++branch) {
          std::string bid = id + "_b" + std::to_string(branch);
          std::string btitle = title + " Parallel " + std::to_string(branch);
          add(bid + "_level", 0.0, 2.0, 1.0, 100.0, ValueDetails::kLinear, "%", btitle + " Level", nullptr);
          add(bid + "_pan", -1.0, 1.0, 0.0, 100.0, ValueDetails::kLinear, "%", btitle + " Pan", nullptr);
          add(bid + "_mute", 0.0, 1.0, 0.0, 1.0, ValueDetails::kIndexed, "", btitle + " Mute", strings::kOffOnNames);
          add(bid + "_solo", 0.0, 1.0, 0.0, 1.0, ValueDetails::kIndexed, "", btitle + " Solo", strings::kOffOnNames);
        }
      }
    }
#endif

    details_lookup_["osc_1_on"].default_value = 1.0f;
    details_lookup_["osc_2_destination"].default_value = 1.0f;
    details_lookup_["osc_3_destination"].default_value = 3.0f;
    details_lookup_["filter_1_osc1_input"].default_value = 1.0f;
    details_lookup_["filter_2_osc2_input"].default_value = 1.0f;

    for (auto& entry : details_lookup_)
      entry.second.string_lookup_size = getStringLookupSize(entry.second.string_lookup);

    std::sort(details_list_.begin(), details_list_.end(), compareValueDetails);
  }

  void ValueDetailsLookup::addParameterGroup(const ValueDetails* list, int num_parameters, int index,
                                             std::string id_prefix, std::string name_prefix, int version) {
    std::string string_num = std::to_string(index + 1);
    addParameterGroup(list, num_parameters, string_num, id_prefix, name_prefix, version);
  }

  void ValueDetailsLookup::addParameterGroup(const ValueDetails* list, int num_parameters, std::string id,
                                             std::string id_prefix, std::string name_prefix, int version) {
    std::string id_start = id_prefix + kIdDelimiter + id + kIdDelimiter;
    std::string name_start = name_prefix + kNameDelimiter + id + kNameDelimiter;

    for (int i = 0; i < num_parameters; ++i) {
      ValueDetails details = list[i];
      if (version > details.version_added)
        details.version_added = version;

      details.name = id_start + details.name;
      details.local_description = details.display_name;
      details.display_name = name_start + details.display_name;
      details_lookup_[details.name] = details;
      details_list_.push_back(&details_lookup_[details.name]);
    }
  }

  ValueDetailsLookup Parameters::lookup_;

} // namespace vital
