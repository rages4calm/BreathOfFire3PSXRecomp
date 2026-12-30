#!/usr/bin/env python3
"""Make the player zip from a finished release build: dist/breathoffire3-<VERSION>-windows-x64.zip (+ .sha256).

    python tools/build.py --disc <American .cue> --mode release
    python tools/build.py --disc <Japanese .cue> --mode release --region japan   (and france, germany, britain)
    python tools/package.py

The same three with --linux make the Linux zip, and with GENSQUASHFS and APPIMAGE_RUNTIME set the AppImage as well (tools/pack_linux.py).

UPSCALER names a folder with Real-ESRGAN (ncnn, Vulkan), which the Companion makes the HD pictures with: windows/ and linux/ with the
program, models/ with realesrgan-x4plus-anime, licenses/. Both programs come from github.com/xinntao/Real-ESRGAN, release v0.2.5.0.

Only the files named here go in: the game, the launcher, the free OpenBIOS, licences. Nothing from a disc, no saves
and nobody's settings; `check` refuses the folder if something does not belong. Needs the .NET 8 SDK (Linux: 10) and Pillow.
"""
import hashlib
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import zipfile

from PIL import Image

from clean_kit_paths import clean
import make_recomplauncher
import make_settings_doc
import pack_linux

ROOT = Path(__file__).resolve().parents[1]
LINUX = "--linux" in sys.argv[1:]
BUILD = ROOT / "build" / ("release-linux" if LINUX else "release")
ENGINE = ROOT / "psxrecomp"
EXE = "BreathOfFire3PSXRecomp" + ("" if LINUX else ".exe")
LAUNCHER = "Breath of Fire III Companion" + ("" if LINUX else ".exe")

GAME = [EXE, "BreathOfFire3PSXRecomp.execution.json", "libSDL3.so.0" if LINUX else "SDL3.dll", "game.toml", "bios/openbios.bin", "bios/OpenBIOS.LICENSE"]
OTHERS = {}                                        # the games of other countries: the build folder, and what goes in from it, the program first
for country in ("japan", "france", "germany", "britain"):
    program = "BreathOfFire3" + country.capitalize()
    OTHERS[ROOT / "build" / (f"release-{country}" + "-linux" * LINUX)] = [program + ("" if LINUX else ".exe"), program + ".execution.json", f"game_{country}.toml"]
MODEL = "hd/models/realesrgan-x4plus-anime"
HD = (["hd/realesrgan-ncnn-vulkan"] if LINUX else ["hd/realesrgan-ncnn-vulkan.exe", "hd/vcomp140.dll"]) + [MODEL + ".bin", MODEL + ".param"]
PLANT = "plants/replacements/" + min(f.name for f in (ROOT / "assets/plants/replacements").iterdir())
PLAYERS = {"settings.toml", "bof3.ini", "input.ini", "controller-mappings.txt", "keybinds.ini"}      # an update must not replace these
DISC = {".cue", ".bin", ".chd", ".iso", ".img", ".mcd", ".mcr", ".srm", ".sav", ".pst", ".ppf", ".xdelta", ".ips",
        ".bps", ".emi", ".str", ".xa", ".c", ".pdb", ".log", ".psxrpl"}


def licences(to, android=False):
    to.mkdir()
    for f in (ENGINE / "runtime/licenses").iterdir():
        shutil.copy2(f, to / f.name)
    shutil.copy2(ENGINE / "LICENSE", to / "psxrecomp-LICENSE.txt")
    shutil.copy2(ROOT / "third_party/audio/LICENSE-dr_libs", to / "dr_libs-LICENSE.txt")
    shutil.copy2(ROOT / "third_party/rcheevos/LICENSE", to / "rcheevos-LICENSE.txt")
    shutil.copy2(ENGINE / "THIRD_PARTY_ATTRIBUTION.md", to / "psxrecomp-THIRD_PARTY_ATTRIBUTION.md")
    for core in sorted((BUILD / "shared-cores").iterdir()):
        source = shared_core(core)
        for f in sorted([*source.glob("LICENSE*"), *source.glob("LICENSES/*"), *source.glob("third_party/*/LICENSE*")]):
            if f.is_file():
                name = f"{core.name}-{f.parent.name + '-' if 'third_party' in f.parts else ''}{f.name}"
                shutil.copy2(f, to / (name if name.endswith((".txt", ".md")) else name + ".txt"))
    if LINUX or android:
        shutil.copy2(Path(cache("SDL3_SOURCE_DIR")) / "LICENSE.txt", to / "SDL3-LICENSE.txt")
        if LINUX:
            launcher_parts(to)
    else:
        tools = Path(cache("CMAKE_C_COMPILER")).parents[1]
        shutil.copy2(tools / "deps/share/licenses/SDL3/LICENSE.txt", to / "SDL3-LICENSE.txt")
        shutil.copy2(tools / "LICENSE.TXT", to / "llvm-mingw-LICENSE.txt")
    for f in (BUILD / "licenses").iterdir():             # curl, yyjson and, off Windows, Mbed TLS
        shutil.copy2(f, to / f.name)
    shutil.copy2(launcher_library() / "LICENSE", to / "CompanionLauncher-LICENSE.txt")


def launcher_parts(to):
    """The Linux launcher is one program with .NET, Avalonia, Skia, HarfBuzz and the Inter font inside."""
    packs = Path(os.environ.get("NUGET_PACKAGES", Path.home() / ".nuget/packages"))

    def newest(name):
        return max((packs / name).iterdir(), key=lambda p: [int(n) for n in re.findall(r"\d+", p.name)])
    for name in ("SkiaSharp", "HarfBuzzSharp"):
        for f in ("LICENSE", "THIRD-PARTY-NOTICES"):
            shutil.copy2(newest(name.lower() + ".nativeassets.linux") / (f + ".txt"), to / f"{name}-{f}.txt")
    for f in ("LICENSE", "THIRD-PARTY-NOTICES"):
        shutil.copy2(newest("microsoft.netcore.app.runtime.linux-x64") / (f + ".TXT"), to / f"dotnet-{f}.txt")
    for f in (ROOT / "packaging/linux/licenses").iterdir():
        shutil.copy2(f, to / f.name)


def cache(key):
    return re.search(rf"^{key}:[A-Z]+=(.*)$", (BUILD / "CMakeCache.txt").read_text(), re.M)[1]


def shared_core(core):
    """The source folder of a shared core of the toolkit."""
    found = [p for p in ENGINE.glob(f"**/{core.name}") if (p / "LICENSE").is_file()]
    if not found:
        sys.exit(f"no source folder with a LICENSE for {core.name}")
    return found[0]


def launcher_library():
    """Where the launcher's packages come from (launcher/nuget.config)."""
    folder = re.search(r'value="([^"]*CompanionLauncher[^"]*)"', (ROOT / "launcher/nuget.config").read_text())[1]
    return (ROOT / "launcher" / folder).resolve().parent


def clean_paths(folder):
    """The launcher library names its builder's .pdb files by full path. Only debuggers read that name."""
    for dll in folder.glob("Companion.*.dll"):
        dll.write_bytes(clean(dll.read_bytes()))


def check(folder):
    bad = []
    names = {os.environ.get("USERNAME", ""), Path.home().name} - {""}
    home = [re.compile(rb"[\\/]Users[\\/]" + re.escape(n.encode()), re.I) for n in names]
    wide = [("\\" + n + "\\").encode("utf-16-le").lower() for n in names]
    for f in folder.rglob("*"):
        if f.is_dir():
            continue
        rel = f.relative_to(folder).as_posix()
        if (f.suffix.lower() in DISC and rel not in ("bios/openbios.bin", MODEL + ".bin")) or f.name in PLAYERS or "saves/" in rel or rel.startswith("diagnostics/"):
            bad.append(f"{rel}: does not belong in a release")
        data = f.read_bytes()
        if any(p.search(data) for p in home) or any(w in data.lower() for w in wide):
            bad.append(f"{rel}: has a path of this PC in it")
        if re.search(rb"gh[pousr]_[A-Za-z0-9]{30,}|github_pat_[A-Za-z0-9_]{30,}", data):
            bad.append(f"{rel}: has a login token in it")
        if b"dear imgui" in data.lower():        # the toolkit's own launcher; this project never ships it
            bad.append(f"{rel}: has recomp-ui in it")
    for need in (*GAME, *(f for files in OTHERS.values() for f in files), LAUNCHER, *HD, PLANT, "recomplauncher.json", "archipelago/bof3.apworld", "README.md", "LICENSE", "licenses/psxrecomp-LICENSE.txt"):
        if not (folder / need).is_file():
            bad.append(f"{need}: missing")
    if bad:
        sys.exit("not a release:\n  " + "\n  ".join(bad))


def main():
    version = (ROOT / "VERSION").read_text().strip()
    for build in (BUILD, *OTHERS):
        built = (build / "psx_game_version.txt").read_text().strip()
        if version not in built:
            sys.exit(f"the game in {build} is version {built}, VERSION says {version}: build it again")
    name = f"breathoffire3-{version}-" + ("linux-x64" if LINUX else "windows-x64")
    stage, archive = ROOT / "dist" / name, ROOT / "dist" / (name + ".zip")
    shutil.rmtree(stage, ignore_errors=True)
    stage.mkdir(parents=True)
    for build, f in [(build, f) for build, files in {BUILD: GAME, **OTHERS}.items() for f in files]:
        (stage / f).parent.mkdir(exist_ok=True)
        shutil.copy2(build / f, stage / f)
    (stage / "assets").mkdir()                     # the picture of the game's window; the toolkit looks for this name
    Image.open(ROOT / "assets/bof3.ico").convert("RGBA").save(stage / "assets/psxrecomp.png")
    shutil.copytree(ROOT / "assets/plants", stage / "plants")        # src/bof3_pictures.cpp
    if LINUX:
        subprocess.run(["llvm-strip", "--strip-all", str(stage / EXE), *(str(stage / files[0]) for files in OTHERS.values())], check=True)
        project, extra = "launcher/desktop/Game.Companion.Desktop.csproj", ["-r", "linux-x64", "--self-contained", "-p:PublishSingleFile=true"]
        (stage / "VERSION").write_text(version + "\n", newline="\n")        # packaging/linux/AppRun compares it
    else:
        project, extra = "launcher/Game.Companion.csproj", []
    # Avalonia's build package would otherwise start a program that reports the build to its makers.
    subprocess.run(["dotnet", "publish", project, "-c", "Release", *extra, "-o", str(stage), "--nologo", "-v", "quiet", "-m:4"],
                   cwd=ROOT, check=True, env=dict(os.environ, AVALONIA_TELEMETRY_OPTOUT="1"))
    for f in stage.glob("*.pdb"):
        f.unlink()
    clean_paths(stage)
    if (ROOT / "docs/SETTINGS.md").read_text(encoding="utf-8") != make_settings_doc.text():
        sys.exit("docs/SETTINGS.md is old: run python tools/make_settings_doc.py")
    shutil.copytree(ROOT / "docs", stage / "docs")
    for f in ("README.md", "CHANGELOG.md", "LICENSE"):
        shutil.copy2(ROOT / f, stage / f)
    make_recomplauncher.main(stage / "recomplauncher.json")
    subprocess.run([sys.executable, "-B", str(ROOT / "tools/apworld/build_apworld.py"), "--out", str(stage / "archipelago/bof3.apworld")], check=True)
    licences(stage / "licenses")
    upscaler = Path(os.environ.get("UPSCALER") or sys.exit("UPSCALER is not set: see the top of this file"))
    (stage / "hd/models").mkdir(parents=True)
    for f in HD:
        shutil.copy2(upscaler / (f[3:] if f.startswith(MODEL) else Path("linux" if LINUX else "windows", f[3:])), stage / f)
    for f in (upscaler / "licenses").iterdir():
        shutil.copy2(f, stage / "licenses" / f.name)
    check(stage)
    made = [archive]
    archive.unlink(missing_ok=True)
    if LINUX:
        pack_linux.make_zip(str(stage), str(archive))
        tools = [os.environ.get(n) for n in ("GENSQUASHFS", "APPIMAGE_RUNTIME")]
        if all(tools):
            made.append(ROOT / "dist" / f"BreathOfFire3-{version}-Linux-x64.AppImage")
            pack_linux.make_appimage(str(stage), str(ROOT / "packaging/linux"), str(ROOT / "assets/bof3.ico"), str(made[1]), *tools)
    else:
        with zipfile.ZipFile(archive, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
            for f in sorted(stage.rglob("*")):
                if f.is_file():
                    z.write(f, f"{name}/{f.relative_to(stage).as_posix()}")
    for f in made:
        digest = hashlib.sha256(f.read_bytes()).hexdigest()
        f.with_name(f.name + ".sha256").write_text(f"{digest}  {f.name}\n", newline="\n")
        print(f"{f} {f.stat().st_size / 1e6:.1f} MB\n{digest}")


if __name__ == "__main__":
    main()
