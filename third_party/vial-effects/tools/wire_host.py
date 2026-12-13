#!/usr/bin/env python3
"""One-time wiring of a Vital-derived host (VialFX, VialSynth, Vital inside VialFX-Bundle) to the shared effects.

    wire_host.py <host root> --vendor <dir of the host's src tree, e.g. src or vendor/vital/src>
                 --effects <path of this checkout inside the host> --gen <generated dir, relative to the host root>

Replaces the hand-written entries of Ultracomb (and inserts the includes of the generated files after the last
built-in effect, the Resonator). Every edit must match exactly once, or nothing is written for that file and the
script stops, so it is safe to re-run. Review the diff afterwards.
"""
import argparse, os, re, sys


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("root")
    ap.add_argument("--vendor", default="src")
    ap.add_argument("--effects", default="third_party/vial-effects")
    ap.add_argument("--gen", default="src/generated/vial_effects")
    ap.add_argument("--unity", default=None, help="directory of the unity build files (default <vendor>/unity_build)")
    a = ap.parse_args()
    root, src = a.root, os.path.join(a.root, a.vendor)
    gen = os.path.join(root, a.gen)
    unity = os.path.join(root, a.unity) if a.unity else os.path.join(src, "unity_build")

    def inc(f, name):
        return '#include "%s"\n' % os.path.relpath(os.path.join(gen, name), os.path.dirname(f))

    def read(f):
        with open(f) as fh:
            return fh.read()

    def write(f, s):
        with open(f, "w") as fh:
            fh.write(s)

    def once(s, old, new, f):
        if s.count(old) != 1:
            sys.exit("error: %s: expected exactly one of %r, found %d" % (f, old, s.count(old)))
        return s.replace(old, new)

    # enum Effect and the skin enum
    f = os.path.join(src, "common/synth_constants.h")
    s = read(f)
    s = once(s, "      kUltracomb,\n", inc(f, "effect_enum.inc"), f)
    write(f, s)
    f = os.path.join(src, "interface/look_and_feel/skin.h")
    s = once(read(f), "      kUltracomb,\n", inc(f, "effect_skin_enum.inc"), f)
    write(f, s)
    f = os.path.join(src, "interface/look_and_feel/skin.cpp")
    s = read(f)
    s = once(s, '    "Ultracomb",\n', inc(f, "effect_skin_names.inc"), f)
    s = once(s, '      { "Ultracomb", Skin::kUltracomb },\n', inc(f, "effect_skin_map.inc"), f)
    write(f, s)
    f = os.path.join(src, "interface/look_and_feel/synth_strings.h")
    s = read(f)
    s = once(s, '    "resonator",\n    "ultracomb"\n', '    "resonator",\n' + inc(f, "effect_ids.inc"), f)
    s = once(s, '    "RESONATOR",\n    "ULTRACOMB",\n', '    "RESONATOR",\n' + inc(f, "effect_titles.inc"), f)
    s = once(s, '    "Resonator",\n    "Ultracomb",\n', '    "Resonator",\n' + inc(f, "effect_names.inc"), f)
    write(f, s)
    f = os.path.join(src, "interface/editor_sections/modulation_matrix.cpp")
    s = once(read(f), '    { "ultracomb_", "Ultracomb" },\n', inc(f, "effect_mod_prefixes.inc"), f)
    write(f, s)

    # parameters
    f = os.path.join(src, "common/synth_parameters.cpp")
    s = read(f)
    i = s.index('    { "ultracomb_on"')
    j = s.index("nullptr },\n", s.index("ultracomb_high_cut")) + len("nullptr },\n")
    s = s[:i] + inc(f, "effect_params.inc") + s[j:]
    s = once(s, '"vibrato", "tremolo", "resonator", "ultracomb" };', '"vibrato", "tremolo", "resonator",\n' + inc(f, "effect_ids.inc") + "                                          };", f)
    s = once(s, '"Vibrato", "Tremolo", "Resonator", "Ultracomb" };', '"Vibrato", "Tremolo", "Resonator",\n' + inc(f, "effect_names.inc") + "                                             };", f)
    s = once(s, "for (int e = 0; e < 17; ++e) {", "for (int e = 0; e < static_cast<int>(sizeof(kEffectIds) / sizeof(kEffectIds[0])); ++e) {", f)
    write(f, s)

    # chain factory (its location differs between hosts)
    cands = [os.path.join(src, p) for p in ("synthesis/effects_engine/fx_effect_chain.h", "synthesis/modules/fx_effect_chain.h",
                                            "synthesis/modules/reorderable_effect_chain.cpp")]
    f = next(c for c in cands if os.path.exists(c) and "UltracombModule" in read(c))
    s = read(f)
    s = once(s, '#include "ultracomb_module.h"\n', inc(f, "effect_module_includes.inc"), f)
    s = once(s, "          case constants::kUltracomb:\n            return new UltracombModule();\n", inc(f, "effect_module_cases.inc"), f)
    write(f, s)

    # effects interface
    f = os.path.join(src, "interface/editor_sections/fx_effects_interface.h")
    s = read(f)
    s = once(s, '#include "ultracomb_section.h"\n', inc(f, "effect_ui_includes.inc"), f)
    s = once(s, '"TREMOLO", "RESONATOR", "ULTRACOMB" };', '"TREMOLO", "RESONATOR",\n' + inc(f, "effect_titles.inc") + "                                              };", f)
    s = once(s, '"Tremolo", "Resonator", "Ultracomb" };', '"Tremolo", "Resonator",\n' + inc(f, "effect_names.inc") + "                                             };", f)
    i = s.index("  // A comb: notches that slide")
    j = s.index("  inline Path typeIcon(int type) {")
    s = s[:i] + s[j:]
    s = once(s, "      case vital::constants::kUltracomb: return ultracombIcon();\n", inc(f, "effect_icon_cases.inc"), f)
    s = once(s, "        case vital::constants::kUltracomb:\n          section_ = std::make_unique<UltracombSection>(title, id);\n          break;\n", inc(f, "effect_ui_cases.inc"), f)
    write(f, s)

    # unity builds
    f = os.path.join(unity, "synthesis.cpp")
    s = read(f).replace('#include "ultracomb_module.cpp"\n', "").replace('#include "ultracomb.cpp"\n', "")
    s = once(s, '#include "resonator_module.cpp"\n', '#include "resonator_module.cpp"\n' + inc(f, "effect_unity_synthesis.inc"), f)
    write(f, s)
    f = os.path.join(unity, "interface_editor_sections.cpp")
    s = read(f).replace('#include "ultracomb_section.cpp"\n', "")
    s = once(s, '#include "resonator_section.cpp"\n', '#include "resonator_section.cpp"\n' + inc(f, "effect_unity_interface.inc"), f)
    write(f, s)
    print("wired %s" % root)


if __name__ == "__main__":
    main()
