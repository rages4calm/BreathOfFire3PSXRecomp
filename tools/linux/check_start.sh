#!/usr/bin/env bash
# Starts a finished Linux release without a disc: check_start.sh <folder with the .AppImage and the .zip> <version> <pictures folder>
# .github/workflows/linux.yml runs it on several distributions. It cannot play the game: the disc is the player's own and is
# never uploaded. It checks what a new system usually breaks: libraries, the launcher's window, the AppImage, SDL.
set -uo pipefail
in="$(cd "$1" && pwd)"; version="$2"; mkdir -p "$3"; out="$(cd "$3" && pwd)"
work="$(mktemp -d)"; fails=0
ok() { echo "ok    $*"; }
bad() { echo "FAIL  $*"; fails=$((fails + 1)); }
image="$in/BreathOfFire3-$version-Linux-x64.AppImage"; zip="$in/breathoffire3-$version-linux-x64.zip"
. /etc/os-release; echo "== $PRETTY_NAME, $(ldd --version 2>&1 | head -1)"

for f in "$image" "$zip"; do ( cd "$in" && sha256sum -c "$(basename "$f").sha256" >/dev/null ) && ok "checksum of $(basename "$f")" || bad "checksum of $(basename "$f")"; done
unset APPIMAGE APPDIR
export HOME="$work/home" SDL_AUDIODRIVER=dummy; mkdir -p "$HOME"
unset XDG_DATA_HOME

# As RecompLauncher uses it: unpacked, from a plain folder, APPIMAGE not set.
cp "$image" "$work/game.AppImage"; chmod +x "$work/game.AppImage"
( cd "$work" && ./game.AppImage --appimage-extract >/dev/null ) && ok "the AppImage unpacks" || bad "the AppImage does not unpack"
root="$work/squashfs-root"; [ -d "$root" ] || root="$work/AppDir"
said="$(cd / && "$root/AppRun" --version)"
[ "$said" = "Breath of Fire III Recomp $version" ] && ok "RecompLauncher's way: the game says '$said'" || bad "the game says '$said'"
said="$(cd / && "$work/game.AppImage" --appimage-extract-and-run --version)"
[ "$said" = "Breath of Fire III Recomp $version" ] && ok "--appimage-extract-and-run starts the game" || bad "--appimage-extract-and-run says '$said'"

mkdir "$work/My Games"; ( cd "$work/My Games" && unzip -q "$zip" ); folder="$work/My Games/breathoffire3-$version-linux-x64"
[ -x "$folder/BreathOfFire3PSXRecomp" ] && [ -x "$folder/Breath of Fire III Companion" ] && ok "the zip's programs can be started" || bad "the zip's programs are not executable"
for f in BreathOfFire3PSXRecomp BreathOfFire3Japan BreathOfFire3France BreathOfFire3Germany BreathOfFire3Britain libSDL3.so.0; do
  missing="$(ldd "$folder/$f" | grep 'not found')"; [ -z "$missing" ] && ok "$f finds its libraries" || bad "$f: $missing"
done

# The game itself without a disc says so, stops, and has kept the player's files in the folder asked for.
nodisc() {   # name, program
  local name="$1"; LIBGL_ALWAYS_SOFTWARE=1 timeout 60 "$2" --hidden-window --no-launcher --data-dir "$work/$name" > "$work/$name.log" 2>&1; local code=$?
  [ $code = 1 ] && grep -q 'no disc image selected' "$work/$name.log" && ok "without a disc the game says so ($name)" || { bad "without a disc: exit $code ($name)"; tail -30 "$work/$name.log" | sed 's/^/      /'; }
  [ -f "$work/$name/settings.toml" ] && ok "settings are in the folder asked for ($name)" || bad "no settings.toml in the folder asked for ($name)"
}
nodisc folder "$folder/BreathOfFire3PSXRecomp"
nodisc unpacked "$root/AppRun"
nodisc japan "$folder/BreathOfFire3Japan"
nodisc france "$folder/BreathOfFire3France"
nodisc germany "$folder/BreathOfFire3Germany"
nodisc britain "$folder/BreathOfFire3Britain"

# A Japanese, French, German or British disc is handed over to the program made for it. These are made up: nothing but the name of the game's program is on them.
for disc in "japan SLPS_009.90" "france SLES_013.19" "germany SLES_013.20" "britain SLES_013.04"; do
set -- $disc; country=$1
head -c 1000000 /dev/zero > "$work/made up.bin"; printf "$2;1" | dd of="$work/made up.bin" bs=1 seek=60000 conv=notrunc 2>/dev/null
printf 'FILE "made up.bin" BINARY\n  TRACK 01 MODE2/2352\n    INDEX 01 00:00:00\n' > "$work/made up.cue"
for from in "$folder/BreathOfFire3PSXRecomp" "$root/AppRun"; do
  LIBGL_ALWAYS_SOFTWARE=1 timeout 10 "$from" --hidden-window --no-launcher --data-dir "$work/handed" --disc "$work/made up.cue" > "$work/handed.log" 2>&1
  grep -q "game_$country.toml" "$work/handed.log" && ok "a disc of $country starts its program ($(basename "$from"))" || { bad "a disc of $country does not start its program ($(basename "$from"))"; head -20 "$work/handed.log" | sed 's/^/      /'; }
done
done

# SDL as the game has it: a window with OpenGL, sound and controllers.
if command -v python3 >/dev/null; then
  LIBGL_ALWAYS_SOFTWARE=1 python3 - "$folder/libSDL3.so.0" <<'PY' && ok "SDL opens a window with OpenGL" || bad "SDL opens no OpenGL window"
import ctypes, sys
sdl = ctypes.CDLL(sys.argv[1])
for name in ("SDL_GetError", "SDL_GetCurrentVideoDriver"): getattr(sdl, name).restype = ctypes.c_char_p
sdl.SDL_CreateWindow.restype = sdl.SDL_GL_CreateContext.restype = sdl.SDL_GL_GetProcAddress.restype = ctypes.c_void_p
sdl.SDL_CreateWindow.argtypes = [ctypes.c_char_p, ctypes.c_int, ctypes.c_int, ctypes.c_uint64]
sdl.SDL_GL_CreateContext.argtypes = [ctypes.c_void_p]
sdl.SDL_Init.restype = ctypes.c_bool
def need(value):
    if not value: sys.exit("      SDL: " + sdl.SDL_GetError().decode())
    return value
need(sdl.SDL_Init(0x10 | 0x20 | 0x2000))
window = need(sdl.SDL_CreateWindow(b"test", 640, 480, 2))
need(sdl.SDL_GL_CreateContext(window))
get = ctypes.CFUNCTYPE(ctypes.c_char_p, ctypes.c_uint)(need(sdl.SDL_GL_GetProcAddress(b"glGetString")))
print("     ", sdl.SDL_GetCurrentVideoDriver().decode(), "-", get(0x1F02).decode())
PY
fi

# The launcher: its window opens and stays, from the zip and from the AppImage's own first start.
show() {   # name, program
  LIBGL_ALWAYS_SOFTWARE=1 "$2" > "$work/$1.log" 2>&1 & local pid=$!
  for _ in $(seq 40); do sleep 1; ids="$(xdotool search --onlyvisible --name 'Breath of Fire' 2>/dev/null)"; [ -n "$ids" ] && break; kill -0 $pid 2>/dev/null || break; done
  sleep 6
  import -window root "$out/$ID-$1.png" 2>/dev/null || magick import -window root "$out/$ID-$1.png"
  if kill -0 $pid 2>/dev/null && [ -n "$ids" ]; then ok "the launcher opens ($1)"; else bad "the launcher does not open ($1)"; sed 's/^/      /' "$work/$1.log" | head -40; fi
  pkill -P $pid 2>/dev/null; kill $pid 2>/dev/null; wait $pid 2>/dev/null; pkill -f 'Breath of Fire III Companion' 2>/dev/null; sleep 1
}
show zip "$folder/Breath of Fire III Companion"
# Up to 0.1.4 the game kept its memory card beside the .AppImage: here is one with a save.
head -c 131072 /dev/zero > "$work/card1.mcd"; printf 'MC' | dd of="$work/card1.mcd" conv=notrunc 2>/dev/null
printf '\121\0\0\0\0\040\0\0\377\377BASLUS-00422A' | dd of="$work/card1.mcd" bs=1 seek=128 conv=notrunc 2>/dev/null
APPIMAGE="$work/game.AppImage" show image "$root/AppRun"
home="$work/Breath of Fire III Recomp"; old="$HOME/.local/share/breath-of-fire-3-recomp"
[ "$(cat "$home/VERSION" 2>/dev/null)" = "$version" ] && [ -x "$home/BreathOfFire3PSXRecomp" ] && ok "the AppImage put the game beside itself" || bad "no game in $home"
[ ! -e "$old" ] && [ "$(du -sk "$HOME" | cut -f1)" -lt 20000 ] && ok "and nothing big in the home folder" || { bad "the home folder has grown:"; du -ak "$HOME" | sort -rn | head -5 | sed 's/^/      /'; }
[ "$(sha256sum < "$work/card1.mcd")" = "$(sha256sum < "$home/saves/card1.mcd")" ] && ok "the save beside the AppImage was brought there" || bad "the save beside the AppImage was not brought to $home/saves"
# As the Companion starts the game there. APPIMAGE is still set, and must not lead the game to the folder of the .AppImage.
APPIMAGE="$work/game.AppImage" LIBGL_ALWAYS_SOFTWARE=1 timeout 60 "$home/BreathOfFire3PSXRecomp" --hidden-window --no-launcher --data-dir "$home" > "$work/started.log" 2>&1
grep -q "loaded game config $home/game.toml" "$work/started.log" && ok "the game finds its own files" || { bad "the game does not find its own files"; head -30 "$work/started.log" | sed 's/^/      /'; }

# A player of 0.7.0 or older has the game in the home folder. It stays there, until Move the game puts it on another drive.
mkdir -p "$(dirname "$old")"; mv "$home" "$old"; note="$HOME/.local/share/breath-of-fire-3-recomp.place"; rm -f "$note"
APPIMAGE="$work/game.AppImage" show before "$root/AppRun"
[ "$(cat "$note" 2>/dev/null)" = "$old" ] && [ ! -e "$home" ] && ok "a game in the home folder stays the one in use" || bad "the game in the home folder is not used"
mkdir -p "$work/SD Card"; new="$work/SD Card"; (cd "$old" && find . -type f ! -name '.*' | sort) > "$work/files before"
BOF3_PLACE_NOTE="$note" LIBGL_ALWAYS_SOFTWARE=1 timeout 90 "$old/Breath of Fire III Companion" --move-game "$new" > "$work/moved.log" 2>&1; code=$?
[ $code = 0 ] && ok "the game moves: $(head -1 "$work/moved.log")" || { bad "the game does not move ($code)"; sed 's/^/      /' "$work/moved.log" | head -20; }
for _ in $(seq 40); do [ -e "$old" ] || break; sleep 1; done
running=""; for p in /proc/[0-9]*; do [ "$(readlink "$p/exe" 2>/dev/null)" = "$new/Breath of Fire III Companion" ] && running=yes; done
[ -n "$running" ] && ok "the launcher runs again from the new folder" || bad "the launcher does not run from the new folder"
[ ! -e "$old" ] && ok "the old folder is gone" || bad "the old folder is still there"
(cd "$new" && find . -type f ! -name '.*' | sort) > "$work/files after"; lost="$(comm -23 "$work/files before" "$work/files after")"
[ -z "$lost" ] && [ -s "$work/files before" ] && ok "every file came along" || bad "missing after the move: $(echo "$lost" | head -5)"
[ "$(sha256sum < "$work/card1.mcd")" = "$(sha256sum < "$new/saves/card1.mcd")" ] && ok "the save too" || bad "the save did not come along"
pkill -f 'Breath of Fire III Companion' 2>/dev/null; sleep 1
APPIMAGE="$work/game.AppImage" show moved "$root/AppRun"
[ ! -e "$old" ] && [ ! -e "$home" ] && [ "$(cat "$note")" = "$new" ] && ok "the AppImage opens the moved game" || bad "the AppImage does not open the moved game"
echo "== $fails failed"; [ $fails = 0 ]
