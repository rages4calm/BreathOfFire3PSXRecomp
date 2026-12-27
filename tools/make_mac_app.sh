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
shopt -s nullglob nocaseglob nocasematch
plays() { "$here/BreathOfFire3PSXRecomp" --check-disc --disc "$1" >/dev/null 2>&1; }
say() { osascript -e 'on run words' -e 'activate' -e 'display alert (item 1 of words) message (item 2 of words)' -e 'end run' "$1" "$2" >/dev/null 2>&1; }
find_disc() { disc=""; for f in "$1"/*.cue "$1"/*.chd; do plays "$f" && { disc="$f"; return; }; done; }

# Copies the disc $1 into the folder $2: a .cue with every .bin it names, in the folders it names them in.
copy_disc() {
    cp "$1" "$2/" || return 1
    case "$1" in *.cue) ;; *) return 0;; esac
    while IFS= read -r f; do
        case "/$f/" in //*|*/../*) return 1;; esac
        mkdir -p "$2/$(dirname "$f")" && cp "$(dirname "$1")/$f" "$2/$f" || return 1
    done < <(tr -d '\r' < "$1" | sed -nE -e 's/^[[:space:]]*FILE[[:space:]]+"([^"]+)".*/\1/p' -e 's/^[[:space:]]*FILE[[:space:]]+([^"[:space:]].*[^[:space:]])[[:space:]]+[[:alnum:]]+[[:space:]]*$/\1/p')
}

find_disc "$home/disc"
while [ -z "$disc" ]; do
    picked="$(osascript -e 'activate' -e 'POSIX path of (choose file with prompt "Choose your Breath of Fire III (USA) disc: the .cue, or a .chd. It is copied into the game'"'"'s own folder." of type {"cue", "chd"})' 2>/dev/null)" || exit 0
    if ! plays "$picked"; then
        say "This disc does not work" "The game needs the American Breath of Fire III (SLUS-00422): a .chd, or the .cue with the .bin files it names beside it. Please choose another file."
        continue
    fi
    new="$(mktemp -d "$home/disc.XXXXXX")" || exit 1
    if copy_disc "$picked" "$new" && find_disc "$new" && [ -n "$disc" ]; then
        # What is still there does not work, or there would be a disc. It is kept, for it can be the player's own.
        old=("$home"/disc/*)
        if [ ${#old[@]} -gt 0 ]; then aside="$(mktemp -d "$home/disc that did not work.XXXXXX")" && mv "${old[@]}" "$aside/"; fi
        mv "$new"/* "$home/disc/"
        find_disc "$home/disc"
    fi
    rm -rf "$new"
    [ -n "$disc" ] || say "The disc could not be copied" "There may be too little space, or the .cue names files that are not beside it. Please try again."
done
export BOF3_LOG=1
cd "$home"
exec "$here/BreathOfFire3PSXRecomp" --no-launcher --disc "$disc" --data-dir "$home/data" "$@"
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
rm -rf "$to/Breath of Fire III.app.new"
mv "$app" "$to/Breath of Fire III.app.new"       # all of it is there before the old one goes
rm -rf "$to/Breath of Fire III.app"
mv "$to/Breath of Fire III.app.new" "$to/Breath of Fire III.app"
echo "$to/Breath of Fire III.app"
