#!/bin/bash
# Puts a finished release build into "Breath of Fire III.app".
#   tools/make_mac_app.sh BUILD_DIR [WHERE]        (WHERE: /Applications)
# The app can be moved anywhere. The player's disc, saves and settings are in ~/Library/Application Support/Breath of Fire III.
set -euo pipefail
repo="$(cd "$(dirname "$0")/.." && pwd)"
build="$(cd "$1" && pwd)"; to="${2:-/Applications}"
exe=BreathOfFire3PSXRecomp
version="$(tr -d '[:space:]' < "$repo/VERSION")"
work="$(mktemp -d)"; trap 'rm -rf "$work"' EXIT
app="$work/Breath of Fire III.app"
mkdir -p "$app/Contents/MacOS" "$app/Contents/Resources"
cp "$build/$exe" "$app/Contents/MacOS/$exe"

# Data lives in Resources and is linked beside the program, where the engine looks: codesign refuses it there directly.
for f in bios assets mods game.toml "$exe.execution.json"; do
    from="$build/$f"; [ -e "$from" ] || from="$repo/$f"
    [ -e "$from" ] || { echo "not in this build: $f"; continue; }
    cp -R "$from" "$app/Contents/Resources/$f"
    ln -s "../Resources/$f" "$app/Contents/MacOS/$f"
done
cp -R "$repo/assets/plants" "$app/Contents/Resources/plants"        # the new trees, src/bof3_pictures.cpp
ln -s "../Resources/plants" "$app/Contents/MacOS/plants"
rm -f "$app/Contents/Resources/mods/state.toml"

cat > "$app/Contents/MacOS/start" <<'EOF'
#!/bin/bash
here="$(cd "$(dirname "$0")" && pwd)"
home="${BOF3_HOME:-$HOME/Library/Application Support/Breath of Fire III}"
mkdir -p "$home/disc" "$home/data"
shopt -s nullglob nocaseglob
find_disc() { discs=("$home"/disc/*.cue "$home"/disc/*.chd); }
find_disc
if [ ${#discs[@]} -eq 0 ]; then
    picked="$(osascript -e 'activate' -e 'POSIX path of (choose file with prompt "Choose your Breath of Fire III (USA) disc: the .cue, or a .chd. It is copied into the game'"'"'s own folder." of type {"cue", "chd"})' 2>/dev/null)" || exit 0
    new="$(mktemp -d "$home/disc.XXXXXX")"
    ok=1; cp "$picked" "$new/" || ok=0
    case "$picked" in *.[cC][uU][eE])
        while IFS= read -r f; do cp "$(dirname "$picked")/$f" "$new/" || ok=0; done < <(tr -d '\r' < "$picked" | sed -nE 's/^[[:space:]]*FILE[[:space:]]+"([^"]+)".*/\1/p');;
    esac
    if [ $ok = 0 ]; then
        rm -rf "$new"
        osascript -e 'display alert "The disc could not be copied" message "A .cue needs the .bin files it names in the same folder."' >/dev/null
        exit 1
    fi
    mv "$new"/* "$home/disc/"; rmdir "$new"
    find_disc
fi
export BOF3_LOG=1
cd "$home"
exec "$here/BreathOfFire3PSXRecomp" --no-launcher --disc "${discs[0]}" --data-dir "$home/data" "$@"
EOF
chmod +x "$app/Contents/MacOS/start"

python3 - "$repo/assets/bof3.ico" "$work/icon.png" <<'EOF' || true
import struct, sys
d = open(sys.argv[1], "rb").read()
best = max((struct.unpack_from("<BBBBHHII", d, 6 + 16 * i) for i in range(struct.unpack_from("<H", d, 4)[0])), key=lambda e: (e[0] or 256))
png = d[best[7]:best[7] + best[6]]
if png[:4] == b"\x89PNG": open(sys.argv[2], "wb").write(png)
EOF
[ -f "$work/icon.png" ] || sips -s format png "$repo/assets/bof3.ico" --out "$work/icon.png" >/dev/null
mkdir "$work/icon.iconset"
for s in 16 32 128 256 512; do
    sips -z $s $s "$work/icon.png" --out "$work/icon.iconset/icon_${s}x$s.png" >/dev/null
    sips -z $((s * 2)) $((s * 2)) "$work/icon.png" --out "$work/icon.iconset/icon_${s}x$s@2x.png" >/dev/null
done
iconutil -c icns "$work/icon.iconset" -o "$app/Contents/Resources/icon.icns"

cat > "$app/Contents/Info.plist" <<EOF
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
  <key>CFBundleName</key><string>Breath of Fire III</string>
  <key>CFBundleIdentifier</key><string>local.breathoffire3recomp</string>
  <key>NSHumanReadableCopyright</key><string>Breath of Fire III Recomp by rages4calm and contributors</string>
  <key>CFBundleExecutable</key><string>start</string>
  <key>CFBundleIconFile</key><string>icon</string>
  <key>CFBundlePackageType</key><string>APPL</string>
  <key>CFBundleVersion</key><string>$version</string>
  <key>CFBundleShortVersionString</key><string>$version</string>
  <key>LSMinimumSystemVersion</key><string>13.3</string>
  <key>LSApplicationCategoryType</key><string>public.app-category.role-playing-games</string>
  <key>NSHighResolutionCapable</key><true/>
</dict></plist>
EOF

codesign --force --sign - "$app/Contents/MacOS/$exe"
codesign --force --sign - "$app"
codesign --verify --strict "$app"
otool -L "$app/Contents/MacOS/$exe" | tail -n +2 | awk '{print $1}' | grep -vE '^(/usr/lib/|/System/)' && { echo "links a library that is not part of macOS"; exit 1; }
rm -rf "$to/Breath of Fire III.app"
mv "$app" "$to/"
echo "$to/Breath of Fire III.app"
