#!/usr/bin/env python3
"""Stages an effect pack folder and its zip from an effects/<id>/effect.json plus a built library.

    make_pack.py <id> <os> <library file> [--version 1.0.0] [--out dist]

<os> is windows-x64, macos-universal or linux-x64. Writes <out>/<id>-<version>-<os>.zip (containing <id>/effect.json,
the library and LICENSE) and <out>/pack.json, the summary VialLauncher reads. The pack's effect.json is the effect's
manifest with the build-only fields removed and version, format, hosts and library added.
"""
import argparse, json, os, shutil, sys, zipfile

HOSTS = {"vialfx": "1.7", "vialsynth": "1.4"}   # first host versions that can load format 1 packs (proposal)
DROP = ("module", "section", "sources", "requires", "slot", "enum", "bundle", "skin_group", "skin_overrides", "credits", "_dir")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("id"); ap.add_argument("os"); ap.add_argument("library")
    ap.add_argument("--version", default="1.0.0")
    ap.add_argument("--out", default="dist")
    ap.add_argument("--effects-dir", default=os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "effects"))
    a = ap.parse_args()
    with open(os.path.join(a.effects_dir, a.id, "effect.json")) as f:
        m = json.load(f)
    lib = os.path.basename(a.library)
    platform = a.os.split("-")[0]
    pack = {k: v for k, v in m.items() if k not in DROP}
    pack["params"] = [p for p in m["params"] if p["id"] != "on"]   # the host owns the power switch
    pack["version"], pack["format"], pack["hosts"] = a.version, 1, HOSTS
    pack["library"] = {platform: lib}
    if m.get("credits"):
        pack["credits"] = m["credits"]
    root = os.path.join(a.out, a.id)
    shutil.rmtree(root, ignore_errors=True)
    os.makedirs(root)
    with open(os.path.join(root, "effect.json"), "w") as f:
        json.dump(pack, f, indent=2); f.write("\n")
    shutil.copy(a.library, os.path.join(root, lib))
    lic = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "LICENSE")
    shutil.copy(lic, os.path.join(root, "LICENSE"))
    zip_path = os.path.join(a.out, "%s-%s-%s.zip" % (a.id, a.version, a.os))
    with zipfile.ZipFile(zip_path, "w", zipfile.ZIP_DEFLATED) as z:
        for name in sorted(os.listdir(root)):
            z.write(os.path.join(root, name), "%s/%s" % (a.id, name))
    summary = {k: pack[k] for k in ("id", "name", "description", "version", "format", "hosts")}
    with open(os.path.join(a.out, "pack.json"), "w") as f:
        json.dump(summary, f, indent=2); f.write("\n")
    print(zip_path)


main()
