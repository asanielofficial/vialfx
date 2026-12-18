# vial-effects

Effect modules shared by **VialFX**, **VialFX-Bundle** and **VialSynth**. Each effect lives in one folder
(`effects/<id>/`) with a manifest, and a generator writes everything the hosts need to register it. Adding or
fixing an effect happens here once; the three hosts pick it up by updating this checkout.

```
effects/ultracomb/
  effect.json            the manifest: identity, parameters, skin colours, which files to compile
  ultracomb.h / .cpp     the DSP (a vital::Processor)
  ultracomb_module.h/.cpp   the SynthModule that exposes the controls of the DSP
  ultracomb_section.h/.cpp  the UI section (a SynthSection) and its icon
tools/gen_effects.py     reads effects/*/effect.json and writes the registration code for one host
tools/new_effect.py      scaffolds a new effect folder
```

## What a host provides

The effect code is written against Vital's own classes (`vital::Processor`, `SynthModule`, `SynthSection`,
`ValueDetails`), so a host is any Vital-derived tree: VialFX, VialFX-Bundle's `vendor/vital`, VialSynth.

1. This repo at `third_party/vial-effects` (a git submodule).
2. A directory for the generated files, for example `src/generated/vial_effects/`, committed.
3. One `#include` of a generated file at each registration point (listed below, done once per host).

After that, nothing in the host changes when an effect is added or edited except re-running the generator:

```
python3 third_party/vial-effects/tools/gen_effects.py \
    --out src/generated/vial_effects --prefix ../../../third_party/vial-effects \
    --skin default.vitalskin --binary-data effects/JuceLibraryCode/BinaryData.cpp effects/JuceLibraryCode/BinaryData.h
```

`--prefix` is the path from the generated files to this repo. `--skin` merges each manifest's `skin_overrides`
into the skin file. `--binary-data` also re-embeds the skin where the build uses a checked-in `BinaryData.cpp`
(skip it when the build embeds the skin itself, as VialFX-Bundle's CMake does). Run with `--check` in CI to fail
when the generated files are stale.

### Registration points

| Generated file | Included at |
| --- | --- |
| `effect_enum.inc` | the `Effect` enum in `synth_constants.h`, after the last built-in effect |
| `effect_params.inc` | the parameter list in `synth_parameters.cpp` |
| `effect_ids.inc`, `effect_names.inc` | the effect id and name tables (`synth_strings.h`, copies in `synth_parameters.cpp`, `fx_effects_interface.h`) |
| `effect_titles.inc` | the upper-case section titles |
| `effect_skin_enum.inc`, `effect_skin_names.inc`, `effect_skin_map.inc` | `skin.h` / `skin.cpp` |
| `effect_mod_prefixes.inc` | the modulation matrix prefix table |
| `effect_module_includes.inc`, `effect_module_cases.inc` | the effect chain factory |
| `effect_ui_includes.inc`, `effect_ui_cases.inc`, `effect_icon_cases.inc` | the effects interface |
| `effect_unity_synthesis.inc`, `effect_unity_interface.inc` | the unity build files |

Slots are consecutive: the first shared effect takes the first free effect type number of the host, and the
numbers are saved in presets, so **never reuse or reorder a slot**.

## Adding an effect

```
python3 tools/new_effect.py myeffect "My Effect" --slot 17
```

creates `effects/myeffect/` from a template (a gain-style DSP, its module, a section and a manifest). Then:

1. **DSP** (`myeffect.h/.cpp`): a `vital::Processor`. Keep it free of UI code and of JUCE; it is compiled into the
   audio engine. Allocate big buffers lazily in `prepare()` rather than in the constructor, because hosts create up to 32
   copies.
2. **Module** (`myeffect_module.h/.cpp`): `createMonoModControl("<id>_<param>")` for every parameter, with exactly
   the names of the manifest. The host renames them for copies (`myeffect_3_gain`) itself.
3. **Section** (`myeffect_section.h/.cpp`): a `SynthSection` constructed as `(String title, const std::string& id)`.
   Create controls with the names `id + "_gain"`, never hard-coded ones, so every copy works. Provide
   `static Path icon()`, the 1x1 icon shown in the effects list.
4. **Manifest** (`effect.json`): the parameters (`id`, `min`, `max`, `default`, `post_offset`, `display_multiply`,
   `scale`, `units`, `display`, optional `strings`), the files to compile, and the skin colours.
5. Run the generator in each host and build. In a host that is not yet wired for it, see "Wiring a host".

Rules that keep an effect portable between hosts:

- Only include Vital headers and the standard library. If you need a helper that lives in another effect (the
  Hilbert pair of `freq_shifter.h`, for example), list that header in the manifest's `requires`.
- No new global state; hosts run several copies.
- The effect must be silent-safe: finite output for any combination of parameters, including the extremes. Add the
  extreme cases to the host's engine test.
- Credit anything the effect is modeled on in `credits` (hosts add it to their NOTICE).

## Manifest reference

```json
{
  "id": "ultracomb", "slot": 16, "name": "Ultracomb", "title": "ULTRACOMB", "skin_group": "Ultracomb",
  "module":  { "header": "ultracomb_module.h",  "class": "UltracombModule"  },
  "section": { "header": "ultracomb_section.h", "class": "UltracombSection" },
  "sources": { "synthesis": ["ultracomb.cpp", "ultracomb_module.cpp"], "interface": ["ultracomb_section.cpp"] },
  "params":  [ { "id": "strength", "min": 0, "max": 1, "default": 1, "post_offset": 0, "display_multiply": 100,
                 "scale": "kLinear", "units": "%", "display": "Ultracomb Strength" } ],
  "skin_overrides": { "...": "colours for this effect's section" }
}
```

## Wiring a host

Do this once per host, on its own branch:

1. Add the submodule: `git submodule add <url of this repo> third_party/vial-effects`.
2. Replace the hand-written entries of the shared effects with the includes of the generated files, as in the
   table above. VialFX is the reference: see `src/generated/vial_effects/` and the commit "Shared effects".
3. Make sure the arrays and constants that were sized for a fixed number of effects use `kMaxEffectTypes`
   (room for 24 types) or `kNumEffects`, and that the CI build runs the generator with `--check`.

## Status

| Effect | Slot | VialFX | VialFX-Bundle | VialSynth |
| --- | --- | --- | --- | --- |
| Ultracomb | 16 | yes | yes | planned |

The effects that predate this repo (Chorus to Resonator) are still registered by hand in each host. They can move
here one at a time: copy their files into a folder, write the manifest, and delete the hand-written entries.

Licensed under GPL-3.0-or-later, as Vital.

## One plugin per effect (VialFX-Bundle, VialLauncher)

Run the generator with `--bundle` and give each effect a `bundle` block in `effect.json`
(`plugin`, `code` = unique 4-character plugin code, `lv2_class`, optional `product`, `midi`, `midi_cc`, `keytrack`).
It then also writes `bundle_*.inc`, `bundle_plugins.cmake` (one `vitalfx_add_plugin` line per effect) and
`bundle_plugin_names.txt`, so a new effect becomes its own installable plugin without touching the host's CMake.

## Loadable packs (format 1)

`sdk/vial_effect.h` is the C interface of a loadable effect pack (see VialLauncher `docs/EFFECT_PACKS.md`);
`sdk/example_gain/` is the smallest pack. `packs/ultracomb/` builds Ultracomb as a pack from the same DSP source
(`make VITAL_SRC=<host>/src`), `tools/make_pack.py` zips it as `<id>-<version>-<os>.zip` with `pack.json`.
In a pack, `setParam` receives the raw control value (the `min`..`max` of `params`) and the library applies its own
scaling; the host owns the power switch (`on` is not part of a pack's `params`).
