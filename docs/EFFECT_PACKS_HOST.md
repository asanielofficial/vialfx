# Effect packs in VialFX: how the loader will work

Status (2026-12-20): the registry, the seven generic pack effects, the pack module, the generated panel and the preset /
modulation naming by pack id are built and tested headless (`engine_test pack-slot`, `pack-gain`, `pack-presets`). Libraries open on a worker thread (the pack effect is bypassed until its library is ready, then binds), and the add menu has
"Rescan effect packs" (a library that failed to open is retried and binds at once; a new, removed or updated pack needs a
restart because a slot's parameter details are fixed at start-up). Not built yet: the first-load notice in the plugin, switches/menus from `strings`, a custom folder setting (until then: the `VIAL_EFFECT_PACKS` environment variable). The pack format is the one in
VialLauncher `docs/EFFECT_PACKS.md`; nothing here changes it.

## Fixed pack slots, named by pack

VialFX's parameter table, effect chain, modulation matrix and skin are static. Instead of making them dynamic, the host
reserves a **pool of generic effect types** after the built-in ones (types 17..23, so up to 7 packs at once):

- each pool type `packfx<k>` has `packfx<k>_on` plus 16 generic parameters `packfx<k>_p0..p15` (a pack has at most 16);
- when a pack is loaded into slot *k*, the details of `packfx<k>_p<i>` (name, range, default, scale, units, strings) are
  filled from the pack's `params`, and unused parameters are hidden;
- slot assignment is by sorted pack id, so it does not depend on install order, **but nothing saved ever contains a slot
  number**: presets and the modulation matrix are written with `<id>` and `<id>.<param id>` and translated at save and load.
  A pack that is not installed leaves its entry in the preset (kept when the preset is saved again), the effect is bypassed
  and shows "missing: <name>".
- the effect copies (`<id>_2_...`) work like the built-in ones.

## Loading

- Folders (spec section 6) are scanned on a worker thread at start-up and on "Rescan effects"; libraries are opened with
  `dlopen`/`LoadLibrary` there, never on the audio thread.
- A pack is skipped, with a message in the plugin, if: `format` is higher than 1, `hosts.vialfx` is missing or newer than the
  running version, the library for this OS is absent, `vial_effect_entry(1)` returns NULL, or it has more than 16 params.
- The module (`PackModule`) creates the instance on the message thread, forwards changed controls with `set_param`
  (raw control value, before display scaling; the pack scales) and runs `process` on the audio thread.
  Power switch, copies, bins and splits are the host's.

## What is verified

`engine_test ultracomb-pack <library>`: the Ultracomb pack, driven through the C interface, matches the built-in effect in
the engine to better than -80 dB (the largest difference is float rounding from the separate build, amplified by the
all-pass chains; the engine passthrough itself is exact to 1e-8).
