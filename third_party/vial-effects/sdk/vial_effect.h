/* Vial effect pack interface, format 1.  License: MIT, so packs may use any license.
 *
 * A pack is a native library that exports ONE function, vial_effect_entry(). Everything is plain C: no C++ types,
 * exceptions or allocation-on-the-audio-thread cross this boundary. See docs of the host (VialFX, VialSynth) and
 * VialLauncher/docs/EFFECT_PACKS.md for the folder layout and effect.json.
 *
 * Threading: create/destroy/reset/loadState/saveState are called on a non-audio thread or while audio is stopped.
 * setParam and process are called on the audio thread, in that order, once per block (setParam may be called at
 * any time before process; the host sends every parameter that changed since the last block). Neither may allocate,
 * lock or block. A pack must not call back into the host except through VialEffectHost.log.
 *
 * Parameters: `index` is the position of the parameter in effect.json "params" (the host-owned "on" switch is not listed
 * there and is never passed). `value` is the value AFTER the host's scaling of the control, exactly what a built-in
 * effect's processor would receive: the control runs from min to max of the parameter, modulation is added, then the
 * "scale" is applied: kLinear v; kQuadratic v^2; kCubic v^3;
 * kQuartic v^4; kSquareRoot sqrt(v); kExponential 2^v; kIndexed the integer index. (Negative v for the power scales is
 * clamped to 0 first.) The "units"/"display_multiply" fields are display only. A pack therefore never scales itself.
 */
#ifndef VIAL_EFFECT_H
#define VIAL_EFFECT_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define VIAL_EFFECT_API_VERSION 1u

#if defined(_WIN32)
  #define VIAL_EFFECT_EXPORT __declspec(dllexport)
#else
  #define VIAL_EFFECT_EXPORT __attribute__((visibility("default")))
#endif

typedef enum { VIAL_LOG_INFO = 0, VIAL_LOG_WARNING = 1, VIAL_LOG_ERROR = 2 } VialLogLevel;

/* Passed to create(). The only call a pack may make into the host. Valid until destroy(). May be NULL fields. */
typedef struct VialEffectHost {
  uint32_t struct_size;                                            /* sizeof(VialEffectHost) */
  void* context;
  void (*log)(void* context, int level, const char* message);       /* not for the audio thread */
} VialEffectHost;

typedef void* VialEffectInstance;

typedef struct VialEffectApi {
  uint32_t struct_size;   /* sizeof(VialEffectApi) the pack was built with; the host reads only fields inside it */
  uint32_t api_version;   /* VIAL_EFFECT_API_VERSION the pack implements */

  /* Required. channels is 2 in format 1. Returns NULL on failure. */
  VialEffectInstance (*create)(double sample_rate, int max_block, int channels, const VialEffectHost* host);
  void (*destroy)(VialEffectInstance);
  /* Clear all internal state (delay lines, filters). Parameters keep their values. */
  void (*reset)(VialEffectInstance);
  void (*set_param)(VialEffectInstance, int index, float value);
  /* in and out hold `channels` pointers to `frames` floats each. In place (in == out) is allowed. */
  void (*process)(VialEffectInstance, const float* const* in, float* const* out, int frames);

  /* Optional (may be NULL). */
  int (*latency_samples)(VialEffectInstance);
  int (*tail_samples)(VialEffectInstance);
  /* Opaque extra state saved in presets. save_state writes at most `capacity` bytes and returns the bytes needed. */
  uint32_t (*save_state)(VialEffectInstance, void* buffer, uint32_t capacity);
  int (*load_state)(VialEffectInstance, const void* data, uint32_t size);   /* returns 0 on success */
} VialEffectApi;

/* The one exported symbol. Returns NULL if the pack cannot work with host_api_version. The table is static. */
VIAL_EFFECT_EXPORT const VialEffectApi* vial_effect_entry(uint32_t host_api_version);
typedef const VialEffectApi* (*VialEffectEntryFn)(uint32_t host_api_version);

#ifdef __cplusplus
}
#endif
#endif
