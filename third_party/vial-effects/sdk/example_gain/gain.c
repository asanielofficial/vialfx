/* Smallest possible pack: a gain. Build: cc -shared -fPIC -O2 -I../ gain.c -o gain.so (gain.dll / gain.dylib). */
#include "vial_effect.h"
#include <stdlib.h>
#include <math.h>

typedef struct { float gain_db; } Gain;

static VialEffectInstance gain_create(double sr, int max_block, int channels, const VialEffectHost* host) {
  (void)sr; (void)max_block; (void)channels; (void)host;
  return calloc(1, sizeof(Gain));
}
static void gain_destroy(VialEffectInstance i) { free(i); }
static void gain_reset(VialEffectInstance i) { (void)i; }
static void gain_set(VialEffectInstance i, int index, float v) { if (index == 0) ((Gain*)i)->gain_db = v; }
static void gain_process(VialEffectInstance i, const float* const* in, float* const* out, int frames) {
  const float g = powf(10.0f, ((Gain*)i)->gain_db / 20.0f);
  for (int c = 0; c < 2; ++c)
    for (int n = 0; n < frames; ++n) out[c][n] = in[c][n] * g;
}

static const VialEffectApi kApi = { sizeof(VialEffectApi), VIAL_EFFECT_API_VERSION,
  gain_create, gain_destroy, gain_reset, gain_set, gain_process, 0, 0, 0, 0 };

VIAL_EFFECT_EXPORT const VialEffectApi* vial_effect_entry(uint32_t v) { return v >= VIAL_EFFECT_API_VERSION ? &kApi : 0; }
