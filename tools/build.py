#!/usr/bin/env python3
"""Generate and build Breath of Fire III Recomp from your own disc.

    python tools/build.py --disc "path/to/Breath of Fire III (USA).cue"
    python tools/build.py --region japan --disc "path/to/Breath of Fire III (Japan).cue"
    python tools/build.py --region france --disc "path/to/Breath of Fire III (France).cue"
    python tools/build.py --region germany --disc "path/to/Breath of Fire III (Germany).cue"
    python tools/build.py --region britain --disc "path/to/Breath of Fire III (Europe).cue"

The disc is only read. The toolkit's own `title.py` is not used: it adds
recomp-ui, and its normal disc preparation copies the whole disc into the
project. Here only the boot program is extracted, into the ignored build/.
"""
import argparse
import hashlib
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tomllib

ROOT = Path(__file__).resolve().parents[1]
ENGINE = ROOT / "psxrecomp"


def run(*argv):
    argv = [str(a) for a in argv]
    print("+ " + subprocess.list2cmdline(argv), flush=True)
    subprocess.run(argv, cwd=ROOT, check=True)


def profile(file, folder):
    """The options for a build that knows what the game really does. The toolkit looks for the counts in one place, and the build does not
    see when they change: their hash is in every command (CMakeLists.txt), so that new counts mean a new build."""
    if not file:
        return ("-DPSX_PGO=", "-DBOF3_PROFILE=")
    (folder / "pgo").mkdir(parents=True, exist_ok=True)
    shutil.copyfile(file, folder / "pgo/default.profdata")
    return ("-DPSX_PGO=use", "-DBOF3_PROFILE=" + hashlib.sha256(file.read_bytes()).hexdigest()[:16])


def android(mode, region):
    """The library alone; tools/package_android.py puts the app around it. The toolkit's own `rebuild` makes programs only."""
    ndk = Path(os.environ.get("ANDROID_NDK_HOME") or sorted((Path(os.environ.get("ANDROID_HOME") or Path(os.environ["LOCALAPPDATA"]) / "Android/Sdk") / "ndk").iterdir())[-1])
    kept = Path.home() / ".local/share/retcomm/toolchains/cmake-clang-v1/latest/bin"           # where the toolkit keeps its compiler
    tool = {n: shutil.which(n, path=str(kept)) or shutil.which(n) or sys.exit(f"{n} is missing") for n in ("cmake", "ninja", "clang", "clang++")}
    tool = {n: re.sub(r"(?i)\.exe$", ".exe", path) for n, path in tool.items()}               # another spelling is another compiler for CMake: it starts over, without zlib
    build = ROOT / "build" / (mode + region + "-android")
    options = {"CMAKE_MAKE_PROGRAM": tool["ninja"], "CMAKE_BUILD_TYPE": "Release", "CMAKE_TOOLCHAIN_FILE": ndk / "build/cmake/android.toolchain.cmake",
               "ANDROID_ABI": "arm64-v8a", "ANDROID_PLATFORM": "android-26", "ANDROID_STL": "c++_static", "PSX_PGO": "", "PSX_ZLIB_FETCH": "ON",
               "PSXRECOMP_HOST_C_COMPILER": tool["clang"], "PSXRECOMP_HOST_CXX_COMPILER": tool["clang++"], "PSXRECOMP_FORCE_SETUP_HOST": "OFF",
               "PSXRECOMP_ALLOW_NO_BIOS": "OFF", "PSXRECOMP_REQUIRE_GAME_C": "ON", "PSXRECOMP_BIOS_EMITTER_BUILD_DIR": ENGINE / "recompiler/build",
               "PSX_DEBUG_TOOLS": "ON" if mode == "debug" else "OFF", "PSX_HEADROOM_COUNTERS": "ON" if mode == "debug" else "OFF", "PSX_RECOMP_UI": "OFF", "PSX_BUILD_MODE": mode, "PSX_HOST_OSD": "ON",
               "PSXRECOMP_ROOT": ENGINE, "Python3_EXECUTABLE": sys.executable}
    if region:
        options["PSX_TITLE_MANIFEST"] = f"title_{region[1:]}.toml"
    run(tool["cmake"], "-S", ROOT, "-B", build, "-G", "Ninja", *(f"-D{k}={v.as_posix() if isinstance(v, Path) else str(v).replace(chr(92), '/')}" for k, v in options.items()))
    run(tool["cmake"], "--build", build, "--parallel", os.environ["CMAKE_BUILD_PARALLEL_LEVEL"], "--target", "psx-runtime")


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--disc", type=Path, required=True)
    p.add_argument("--mode", choices=("quick", "release", "debug"), default="release")
    p.add_argument("--jobs", type=int, default=8)
    p.add_argument("--linux", action="store_true", help="the Linux game, made on another system: cmake/linux_x64_toolchain.cmake")
    p.add_argument("--android", action="store_true", help="the Android app's library; needs NDK 28 (ANDROID_NDK_HOME, or the newest in the Android SDK)")
    p.add_argument("--region", choices=("japan", "france", "germany", "britain"), help="the game of another country, from its own disc")
    p.add_argument("--step", choices=("all", "generate", "build"), default="all")
    p.add_argument("--train", action="store_true", help="a build that counts what the game does while it is played, for --profile")
    p.add_argument("--profile", type=Path, help="what --train counted, merged with llvm-profdata: the compiler then favours what is really used (README.md, Building)")
    a = p.parse_args()
    disc = a.disc.resolve(strict=True)
    os.environ["CMAKE_BUILD_PARALLEL_LEVEL"] = str(a.jobs)
    os.environ["PSXRECOMP_AOT_WORKERS"] = str(min(a.jobs, 4))
    cli = (sys.executable, ENGINE / "psxrecomp_cli.py")
    region = f"-{a.region}" if a.region else ""
    config = ROOT / (f"game_{a.region}.toml" if a.region else "game.toml")
    prepare = tomllib.loads(config.read_text(encoding="utf-8"))["prepare_disc"]
    boot = ROOT / prepare["out_dir"] / prepare["boot_exe"]
    if a.region:                                    # the toolkit has one place for the list of code files; this game has another one
        cli = (sys.executable, "-c", "import sys, pathlib; sys.path.insert(0, 'psxrecomp'); import psxrecomp_cli as c; "
               f"c.AOT_PROFILE_RELPATH = pathlib.Path('aot/overlays_{a.region}.json'); sys.exit(c.main())")
    common = ("--project-root", ROOT, "--config", config, "--disc", disc)
    if a.step != "build":
        if not boot.is_file():
            boot.parent.mkdir(parents=True, exist_ok=True)
            run(sys.executable, ENGINE / "tools/new_project_layout/probe_disc.py", disc,
                "--identity-only", "--write-boot-exe", boot.parent, "--json-out", boot.parent / "probe.json")
        run(*cli, "generate", *common, "--no-toolchain-download")
    if a.step != "generate" and a.android:
        android(a.mode, region)
    elif a.step != "generate":
        # The debug build is the one tools/robot drives: full speed, with the toolkit's remote control in. Only that one reads the counters.
        options = ("-DPSX_RECOMP_UI=OFF", *(f"-D{name}=" + ("ON" if a.mode == "debug" else "OFF") for name in ("PSX_DEBUG_TOOLS", "PSX_HEADROOM_COUNTERS")),
                   "-DPSX_BUILD_MODE=" + a.mode, "-DPSX_HOST_OSD=ON",
                   "-DCMAKE_BUILD_TYPE=" + ("Debug" if a.mode == "quick" else "Release"),
                   "-DPSXRECOMP_ROOT=" + ENGINE.as_posix(),
                   "-DPython3_EXECUTABLE=" + Path(sys.executable).as_posix())
        folder = ROOT / "build" / ("train" if a.train else a.mode + region + "-linux" * a.linux)
        if a.train:
            options += ("-DPSX_PGO=generate",)
        else:
            options += profile(a.profile, folder)
        if a.region:
            options += (f"-DPSX_TITLE_MANIFEST=title_{a.region}.toml",)
        if sys.platform == "darwin":        # nothing of Homebrew in the program
            options += ("-DCMAKE_DISABLE_FIND_PACKAGE_SDL3=ON", "-DCMAKE_DISABLE_FIND_PACKAGE_OpenSSL=ON", "-DCMAKE_OSX_DEPLOYMENT_TARGET=13.3")
        if a.linux:
            options += ("-DCMAKE_TOOLCHAIN_FILE=" + (ROOT / "cmake/linux_x64_toolchain.cmake").as_posix(),
                        *(f"-D{name}={os.environ[name]}" for name in ("PKG_CONFIG_EXECUTABLE", "WAYLAND_SCANNER") if name in os.environ))
        run(*cli, "rebuild", *common, "--build-dir", folder, "--no-pgo",
            "--no-toolchain-download", *("--cmake-extra=" + o for o in options))


if __name__ == "__main__":
    main()
