#!/usr/bin/env python3
"""
Friendly setup & port helper inspired by nx2arm/nx2android.
Checks required host tools (Android NDK, CMake, C++ compiler) and runs
the loader/manifest check on an unencrypted NSO0 file.
"""
import os
import shutil
import subprocess
import sys
from pathlib import Path

def check_environment():
    print("=== Android Port Setup Check ===")
    checks = {
        "g++": shutil.which("g++"),
        "clang++": shutil.which("clang++"),
        "cmake": shutil.which("cmake"),
        "ANDROID_NDK_HOME": os.environ.get("ANDROID_NDK_HOME"),
    }
    for name, val in checks.items():
        status = f"OK ({val})" if val else "MISSING"
        print(f"  {name:18s}: {status}")
    return checks

def main():
    checks = check_environment()
    if len(sys.argv) < 2 or sys.argv[1] == "--check-only":
        print("\nUsage: python3 tools/port_wizard.py <main.nso | --self-test>")
        return 0

    target = sys.argv[1]
    loader = Path("switch_loader")
    if not loader.exists():
        if not checks["g++"]:
            print("Error: install g++ or build with Android NDK CMake first.")
            return 1
        print("\nBuilding host loader...")
        src_files = sorted(str(p) for p in Path("src").glob("*.cpp"))
        subprocess.check_call([
            "g++", "-std=c++20", "-O2", "-Isrc", *src_files, "-o", str(loader)
        ])

    print(f"\nRunning loader on {target}...")
    return subprocess.call([str(loader), target])

if __name__ == "__main__":
    raise SystemExit(main())
