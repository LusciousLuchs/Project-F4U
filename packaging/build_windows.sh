#!/bin/bash
# Builds the Windows release of Flight Deck from Linux:
#   dist/FlightDeck/                         the game (FlightDeck.exe with the data embedded, the extension DLL)
#   dist/FlightDeck-<version>-win64.zip      portable build (also what to add to Steam for Proton)
#   dist/FlightDeck-<version>-Setup.exe      installer (per user; the game updates itself with it)
#   dist/install-linux.sh                    Linux installer/launcher (runs the Windows build with Proton or Wine)
#   and the Foundry engine build (a preview, installed as its own program):
#   dist/FlightDeck-Foundry/                 FlightDeck-Foundry.exe and assets/models
#   dist/FlightDeck-Foundry-<version>-win64.zip, dist/FlightDeck-Foundry-<version>-Setup.exe
#   dist/SHA256SUMS                          checksums the in-game updaters and the Linux script verify
#
# Needs: cmake, mingw-w64 (x86_64-w64-mingw32-g++-posix), Godot 4.8 with its export templates installed,
# makensis (NSIS 3), zip and python3; the Foundry build needs the thirdparty/foundry submodule.
#   GODOT=/path/to/godot VERSION=1.0.0 packaging/build_windows.sh
# SKIP_GODOT=1 builds only the Foundry packages; SKIP_FOUNDRY=1 only the Godot ones.
set -euo pipefail
cd "$(dirname "$0")/.."
GODOT=${GODOT:-godot}
VERSION=${VERSION:-$(sed -n 's/^config\/version="\(.*\)"/\1/p' project/project.godot)}
JOBS=${JOBS:-$(nproc)}

SKIP_GODOT=${SKIP_GODOT:-0}
SKIP_FOUNDRY=${SKIP_FOUNDRY:-0}
rm -rf dist && mkdir -p dist
files=()

if [ "$SKIP_GODOT" != 1 ]; then
echo "== extension (Windows, release)"
cmake -B build-win-rel -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-w64.cmake -DCMAKE_BUILD_TYPE=Release -DGODOTCPP_TARGET=template_release -DFD_FOUNDRY=OFF >/dev/null
cmake --build build-win-rel --target flight_deck -j"$JOBS"

echo "== export"
"$GODOT" --headless --path project --import >/dev/null 2>&1 || true
mkdir -p dist/FlightDeck
"$GODOT" --headless --path project --export-release "Windows Desktop" ../dist/FlightDeck/FlightDeck.exe
test -f dist/FlightDeck/FlightDeck.exe
test -f dist/FlightDeck/libflight_deck.windows.template_release.x86_64.dll
cp packaging/PLAYING.txt dist/FlightDeck/
cp project/icon.png dist/FlightDeck/FlightDeck.png        # the Linux menu entry's icon
# Windows line endings for the text file people open in Notepad
sed -i 's/$/\r/' dist/FlightDeck/PLAYING.txt

echo "== portable zip"
(cd dist && zip -qr "FlightDeck-$VERSION-win64.zip" FlightDeck)

echo "== installer"
makensis -V2 -DVERSION="$VERSION" -DSRCDIR=../dist/FlightDeck -DOUTFILE="../dist/FlightDeck-$VERSION-Setup.exe" packaging/installer.nsi
echo "== Linux launcher"
install -m 755 packaging/install-linux.sh dist/install-linux.sh
files+=("FlightDeck-$VERSION-Setup.exe" "FlightDeck-$VERSION-win64.zip" install-linux.sh)
fi

if [ "$SKIP_FOUNDRY" != 1 ]; then
echo "== Foundry build (Windows, release)"
test -f thirdparty/foundry/CMakeLists.txt || { echo "thirdparty/foundry is missing: git submodule update --init thirdparty/foundry"; exit 1; }
cmake -B build-win-foundry -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-w64.cmake -DCMAKE_BUILD_TYPE=Release -DFD_GODOT=OFF -DFD_FOUNDRY=ON \
      -DFD_FOUNDRY_DIR="$PWD/thirdparty/foundry" >/dev/null
cmake --build build-win-foundry --target FlightDeck-Foundry -j"$JOBS"
F=dist/FlightDeck-Foundry
mkdir -p "$F/assets/models"
cp build-win-foundry/FlightDeck-Foundry.exe "$F/"
cp project/assets/models/*.glb "$F/assets/models/"
python3 packaging/playing_foundry.py packaging/PLAYING.txt "$F/PLAYING.txt"
sed -i 's/$/\r/' "$F/PLAYING.txt"
(cd dist && zip -qr "FlightDeck-Foundry-$VERSION-win64.zip" FlightDeck-Foundry)
makensis -V2 -DFOUNDRY -DVERSION="$VERSION" -DSRCDIR=../dist/FlightDeck-Foundry \
         -DOUTFILE="../dist/FlightDeck-Foundry-$VERSION-Setup.exe" packaging/installer.nsi
files+=("FlightDeck-Foundry-$VERSION-Setup.exe" "FlightDeck-Foundry-$VERSION-win64.zip")
fi

echo "== checksums"
(cd dist && sha256sum "${files[@]}" > SHA256SUMS)
ls -la dist
