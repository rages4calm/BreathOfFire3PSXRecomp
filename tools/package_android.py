#!/usr/bin/env python3
"""Make the Android app from a finished library: dist/breathoffire3-<VERSION>-android-arm64.apk (+ .sha256).

    python tools/build.py --disc <American .cue> --mode release --android
    python tools/build.py --disc <Japanese .cue> --mode release --android --region japan
    python tools/build.py --disc <French .cue> --mode release --android --region france
    python tools/build.py --disc <German .cue> --mode release --android --region germany
    python tools/build.py --disc <British .cue> --mode release --android --region britain
    python tools/package_android.py

Only the files named here go in: the game, the launcher, the free OpenBIOS, licences. Never a disc, a save or anyone's settings.

Signing: BOF3_KEYSTORE, BOF3_KEY_ALIAS and BOF3_KEYSTORE_PASS_FILE (the password on two lines, the same twice: apksigner reads
one line per password). Without them the app gets this computer's debug key: fine for testing, never for a release, since
Android only updates an app that was signed with the same key.

Needs the Android SDK with NDK 28, JDK 21 (JAVA_HOME), the .NET 10 SDK with its android workload, and Pillow.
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

import package

ROOT = package.ROOT
BUILD = package.BUILD = ROOT / "build/release-android"
LIBRARIES = {"libmain.so": BUILD, "libjapan.so": ROOT / "build/release-japan-android", "libfrance.so": ROOT / "build/release-france-android",
             "libgermany.so": ROOT / "build/release-germany-android", "libbritain.so": ROOT / "build/release-britain-android"}      # GameActivity.java loads one of them
APP = ROOT / "launcher/android"
SDK = Path(os.environ.get("ANDROID_HOME") or Path(os.environ.get("LOCALAPPDATA", "")) / "Android/Sdk")
DATA = ["game.toml", "game_japan.toml", "game_france.toml", "game_germany.toml", "game_britain.toml", "bios/openbios.bin", "bios/OpenBIOS.LICENSE"]


def licences(to):
    package.licences(to, android=True)
    for f in (APP / "licenses").iterdir():
        shutil.copy2(f, to / f.name)
    packs = Path(os.environ.get("NUGET_PACKAGES", Path.home() / ".nuget/packages"))
    dotnet = Path(shutil.which("dotnet")).resolve().parent / "packs"

    def newest(paths):
        return max(paths, key=lambda p: [int(n) for n in re.findall(r"\d+", p.as_posix())])
    for name in ("SkiaSharp", "HarfBuzzSharp"):
        for f in ("LICENSE", "THIRD-PARTY-NOTICES"):
            shutil.copy2(newest((packs / (name.lower() + ".nativeassets.android")).glob(f"*/{f}.txt")), to / f"{name}-{f}.txt")
    for f in ("LICENSE", "THIRD-PARTY-NOTICES"):
        shutil.copy2(newest(dotnet.glob(f"Microsoft.Android.Runtime.Mono.*.android-arm64/*/{f}.TXT")), to / f"dotnet-android-{f}.txt")


def check(apk):
    """Everything in the app, by its name and by what is inside."""
    names = {n for n in (os.environ.get("USERNAME", ""), Path.home().name) if n}
    home = [re.compile(rb"[\\/]Users[\\/]" + re.escape(n.encode()), re.I) for n in names]
    wide = [("\\" + n + "\\").encode("utf-16-le").lower() for n in names]
    bad = []
    with zipfile.ZipFile(apk) as z:
        inside = z.namelist()
        for n in inside:
            rel, data = n.removeprefix("assets/game/"), z.read(n)
            if n.startswith("assets/") and (Path(n).suffix.lower() in package.DISC and rel != "bios/openbios.bin" or Path(n).name in package.PLAYERS or "saves/" in n):
                bad.append(f"{n}: does not belong in a release")
            if any(p.search(data) for p in home) or any(w in data.lower() for w in wide):
                bad.append(f"{n}: has a path of this PC in it")
            if re.search(rb"gh[pousr]_[A-Za-z0-9]{30,}|github_pat_[A-Za-z0-9_]{30,}", data):
                bad.append(f"{n}: has a login token in it")
            if b"dear imgui" in data.lower():
                bad.append(f"{n}: has recomp-ui in it")
    for need in (*(f"lib/arm64-v8a/{n}" for n in LIBRARIES), *(f"assets/game/{n}" for n in (*DATA, "assets/psxrecomp.png", "LICENSE", "README.md", "licenses/psxrecomp-LICENSE.txt", "licenses/SDL3-LICENSE.txt"))):
        if need not in inside:
            bad.append(f"{need}: missing")
    # .NET must leave them to GameActivity: it would load them, one over the other, in every process of the app.
    early = (APP / "obj/Release/net10.0-android/android-arm64/android/environment.arm64-v8a.ll").read_text(encoding="utf-8")
    names = {m[1]: m[2] for m in re.finditer(r"^(@\.DSOCacheEntry\.\d+_name) = .*c\"([^\"\\]+)", early, re.M)}
    if not {*LIBRARIES} <= {*names.values()}:
        bad.append(f"the list of libraries to load early has another form: {sorted(names.values())}")
    for m in re.finditer(r"i1 (true|false), ; bool is_jni_library\s+ptr (@\.DSOCacheEntry\.\d+_name)", early):
        if m[1] == "true" and names.get(m[2]) in LIBRARIES:
            bad.append(f"{names[m[2]]}: .NET would load it at the start")
    # The game's own settings are read while its library loads, so the provider that names their folder has to be the first.
    merged = (APP / "obj/Release/net10.0-android/android-arm64/android/AndroidManifest.xml").read_text(encoding="utf-8")
    first = {m[1]: int(re.search(r'initOrder="(\d+)"', m[0])[1]) for m in re.finditer(r'<provider [^>]*android:name="([^"]+)"[^>]*>', merged) if 'process=":game"' in m[0]}
    if not first or max(first, key=first.get) != "org.breathoffire3.companion.FolderFirst":
        bad.append(f"the game's folder is not named before its library loads: {first}")
    if bad:
        sys.exit("not a release:\n  " + "\n  ".join(bad))


def main():
    version = (ROOT / "VERSION").read_text().strip()
    for build in LIBRARIES.values():
        built = (build / "psx_game_version.txt").read_text().strip()
        if version not in built:
            sys.exit(f"the library in {build} is version {built}, VERSION says {version}: build it again")
    native = APP / "native/arm64-v8a"
    native.mkdir(parents=True, exist_ok=True)
    strip = next((Path(package.cache("CMAKE_ANDROID_NDK") if "CMAKE_ANDROID_NDK:" in (BUILD / "CMakeCache.txt").read_text() else sorted((SDK / "ndk").iterdir())[-1])).glob("toolchains/llvm/prebuilt/*/bin/llvm-strip*"))
    for name, build in LIBRARIES.items():
        subprocess.run([str(strip), "--strip-unneeded", "-o", str(native / name), str(build / "libmain.so")], check=True)

    stage = APP / "package"
    shutil.rmtree(stage, ignore_errors=True)
    for f in DATA:
        (stage / f).parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2((LIBRARIES["lib" + f[5:-5] + ".so"] if f.startswith("game_") else BUILD) / f, stage / f)
    (stage / "assets").mkdir()
    Image.open(ROOT / "assets/bof3.ico").convert("RGBA").save(stage / "assets/psxrecomp.png")
    for f in ("README.md", "LICENSE"):
        shutil.copy2(ROOT / f, stage / f)
    licences(stage / "licenses")

    sign = []
    if os.environ.get("BOF3_KEYSTORE"):
        word = "file:" + os.environ["BOF3_KEYSTORE_PASS_FILE"]
        sign = ["-p:AndroidKeyStore=true", "-p:AndroidSigningKeyStore=" + os.environ["BOF3_KEYSTORE"], "-p:AndroidSigningKeyAlias=" + os.environ["BOF3_KEY_ALIAS"],
                "-p:AndroidSigningStorePass=" + word, "-p:AndroidSigningKeyPass=" + word]
    out = APP / "bin/Release/net10.0-android/android-arm64/publish"
    shutil.rmtree(out, ignore_errors=True)
    shutil.rmtree(APP / "obj/Release", ignore_errors=True)        # a second build over the first leaves out files of Android's libraries
    java = ["-p:JavaSdkDirectory=" + os.environ["JAVA_HOME"]] if os.environ.get("JAVA_HOME") else []
    subprocess.run(["dotnet", "publish", "Game.Companion.Android.csproj", "-c", "Release", "-r", "android-arm64", "--nologo", "-v", "quiet", "-m:4", f"-p:AndroidSdkDirectory={SDK}", *java,
                    "-p:SdlJava=" + (BUILD / "_deps/sdl3-src/android-project/app/src/main/java").as_posix(), *sign], cwd=APP, check=True,
                   env=dict(os.environ, AVALONIA_TELEMETRY_OPTOUT="1", MSBUILDDISABLENODEREUSE="1", DOTNET_CLI_USE_MSBUILD_SERVER="0"))
    apk = max(out.glob("*-Signed.apk"), key=lambda p: p.stat().st_mtime)
    check(apk)
    to = ROOT / "dist" / f"breathoffire3-{version}-android-arm64.apk"
    to.parent.mkdir(exist_ok=True)
    shutil.copy2(apk, to)
    digest = hashlib.sha256(to.read_bytes()).hexdigest()
    to.with_name(to.name + ".sha256").write_text(f"{digest}  {to.name}\n", newline="\n")
    print(f"{to} {to.stat().st_size / 1e6:.1f} MB{'' if sign else ', signed with this computer' + chr(39) + 's debug key: for testing only'}\n{digest}")


if __name__ == "__main__":
    main()
