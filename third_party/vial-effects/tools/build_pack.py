#!/usr/bin/env python3
"""Builds a pack library for this OS from packs/<id>/build.json.

    build_pack.py <id> --vital-src <host>/src --out <dir>

Writes <out>/<library>.so (Linux), .dylib (macOS, universal, ad-hoc signed) or .dll (Windows, MinGW) and prints its path.
"""
import argparse, json, os, platform, subprocess, sys


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("id")
    ap.add_argument("--vital-src", required=True)
    ap.add_argument("--out", default="dist/lib")
    a = ap.parse_args()
    here = os.path.dirname(os.path.abspath(__file__))
    pack_dir = os.path.join(here, "..", "packs", a.id)
    with open(os.path.join(pack_dir, "build.json")) as f:
        cfg = json.load(f)
    sub = lambda p: os.path.normpath(os.path.join(pack_dir, p.replace("{vital}", os.path.abspath(a.vital_src))))
    system = platform.system()
    os.makedirs(a.out, exist_ok=True)
    flags = ["-std=c++14", "-O2", "-fvisibility=hidden", "-ffast-math", "-w"]
    flags += ["-D" + d for d in cfg["defines"]] + ["-I" + sub(i) for i in cfg["includes"]]
    if system == "Darwin":
        out = os.path.join(a.out, cfg["library"] + ".dylib")
        cmd = ["clang++", "-arch", "x86_64", "-arch", "arm64", "-mmacosx-version-min=10.13", "-dynamiclib", "-fPIC"] + flags
    elif system == "Windows":
        out = os.path.join(a.out, cfg["library"] + ".dll")
        cmd = ["g++", "-shared", "-msse2", "-static-libgcc", "-static-libstdc++"] + flags
    else:
        out = os.path.join(a.out, cfg["library"] + ".so")
        cmd = ["g++", "-shared", "-fPIC", "-msse2", "-static-libstdc++", "-static-libgcc", "-Wl,--exclude-libs,ALL",
               "-Wl,--no-undefined"] + flags
    cmd += [sub(s) for s in cfg["sources"]] + ["-o", out]
    subprocess.check_call(cmd)
    if system == "Darwin":
        subprocess.check_call(["codesign", "--force", "--sign", "-", out])   # ad-hoc signature
    print(out)


main()
