#!/bin/bash
# Builds the Endless Keeper package from this checkout: the launcher, the game, its DLLs and game data, made the way KeeperFX
# makes its alpha patches, plus the Unicode fonts and the Endless Mode stub level's map files. The setup
# (installer/endless-keeper.iss) carries this package and lays it over the KeeperFX base game.
#
# Usage (Linux or WSL, with the tools of the Development Guide):  installer/make-package.sh [output.7z]
# Output: pkg/endless-keeper.7z, or the given file.
# Release runners may request one part with the second argument: win32 writes
# a staging tar, win64 writes just the x64 payload into the given directory.
set -euo pipefail
cd "$(dirname "$0")/.."
PART=${2:-all}
case "$PART" in
  all) OUTPUT=${1:-pkg/endless-keeper.7z} ;;
  win32|win64) OUTPUT=${1:?a separate staging destination is required} ;;
  *) echo "unknown package part: $PART" >&2; exit 2 ;;
esac
# The KeeperFX build Endless Keeper is built on (the version the game reports; it must match the game data).
BUILD_NUMBER=${BUILD_NUMBER:-$(cat installer/keeperfx-build.txt)}
SUFFIX=Alpha
# Endless Keeper's own release number and stage, on the main menu over the KeeperFX version (the release workflow
# sets them; any other build says "dev")
ENDLESS_RELEASE=${ENDLESS_RELEASE:-dev}
ENDLESS_STAGE=${ENDLESS_STAGE:-Alpha}
VER=(BUILD_NUMBER=$BUILD_NUMBER PACKAGE_SUFFIX=$SUFFIX ENDLESS_RELEASE=$ENDLESS_RELEASE ENDLESS_STAGE=$ENDLESS_STAGE)
echo "KeeperFX build $BUILD_NUMBER, Endless Keeper $ENDLESS_RELEASE - $ENDLESS_STAGE"

build64() (
  if [[ -n ${EK_CCACHE_ROOT:-} ]]; then export CCACHE_DIR="$EK_CCACHE_ROOT/win64"; fi
  echo "== game, 64-bit"
  cmake -S . -B out64 -G Ninja -DCMAKE_TOOLCHAIN_FILE=build/cmake/toolchains/mingw64.cmake \
    -DCMAKE_BUILD_TYPE=RelWithDebInfo -DBUILD_NUMBER=$BUILD_NUMBER -DPACKAGE_SUFFIX=$SUFFIX \
    -DENDLESS_RELEASE=$ENDLESS_RELEASE -DENDLESS_STAGE=$ENDLESS_STAGE > /dev/null
  cmake --build out64 --target keeperfx > /dev/null
)

stage64() {
  mkdir -p "$1"
  echo "== 64-bit game in x64 (with its SDL3 DLLs; started there, it plays from the game folder above)"
  cp out64/keeperfx.exe "$1"/EndlessKeeper.exe
  cp out64/deps/sdl3/SDL3-*/x86_64-w64-mingw32/bin/SDL3.dll \
     out64/deps/sdl3_mixer/SDL3_mixer-*/x86_64-w64-mingw32/bin/SDL3_mixer.dll \
     out64/deps/sdl3_image/SDL3_image-*/x86_64-w64-mingw32/bin/SDL3_image.dll "$1"/
}

if [[ $PART == win64 ]]; then
  build64
  stage64 "$OUTPUT"
  exit 0
fi

if [[ -n ${EK_CCACHE_ROOT:-} ]]; then export CCACHE_DIR="$EK_CCACHE_ROOT/win32"; fi
echo "== engine graphics"
make "${VER[@]}" pkg-enginegfx > /dev/null
echo "== game"
cmake -S . -B out -G Ninja -DCMAKE_TOOLCHAIN_FILE=build/cmake/toolchains/mingw32.cmake \
  -DCMAKE_BUILD_TYPE=RelWithDebInfo -DBUILD_NUMBER=$BUILD_NUMBER -DPACKAGE_SUFFIX=$SUFFIX \
  -DENDLESS_RELEASE=$ENDLESS_RELEASE -DENDLESS_STAGE=$ENDLESS_STAGE > /dev/null
cmake --build out --target keeperfx keeperfx_hvlog > /dev/null
if [[ $PART == all ]]; then build64; fi
echo "== game data"
make "${VER[@]}" pkg-assemble > /dev/null

echo "== the Zombie's eye palette (its mod is in mods/zombie, switched on by mods/load_order.cfg)"
mkdir -p pkg/data
cp config/mods/zombie/data/zompal.pal pkg/data/
rm -rf pkg/mods/zombie/data

echo "== Dark Forest terrain and footsteps, stronghold objectives and Undead wards"
mkdir -p pkg/fxdata pkg/levels/endless_cfgs
cp config/data/tmap[ab]014.dat config/data/tmapb015.dat pkg/data/
cp config/fxdata/forest_*.wav pkg/fxdata/
cp levels/endless_cfgs/strongholds.zip levels/endless_cfgs/undead_eyes.zip levels/endless_cfgs/vaults.zip levels/endless_cfgs/abyss.zip levels/endless_cfgs/quakemaster.zip pkg/levels/endless_cfgs/

echo "== launcher (ek-launcher.exe: what players start; the game is EndlessKeeper.exe since 2026-11-28)"
launcher/build.sh out/launcher > /dev/null
cp out/launcher/ek-launcher.exe pkg/
# the bridge keeperfx.exe (launcher/keeperfx_bridge.c): launchers of 18.1 and older accept only an update that holds a
# keeperfx.exe and start the game by that name; it starts EndlessKeeper.exe. The new launcher removes it, the setup
# leaves it out.
mkdir -p pkg/x64
cp out/launcher/keeperfx-bridge.exe pkg/keeperfx.exe
cp out/launcher/keeperfx-bridge.exe pkg/x64/keeperfx.exe

if [[ $PART == all ]]; then stage64 pkg/x64; fi

echo "== Unicode fonts"
( cd tools/fxfontmaker
  python3 rescale_unifont_hex.py unifont-17.0.04.hex unifont12.hex > /dev/null
  python3 bdf_to_hex.py wenquanyi_9pt.bdf wenquanyi.hex > /dev/null
  python3 merge_hex.py unifont12.hex wenquanyi.hex merged12.hex > /dev/null
  python3 unifont_hex_to_binary.py unifont-17.0.04.hex font16.fxfont 16 > /dev/null
  python3 unifont_hex_to_binary.py unifont_jp-17.0.04.hex font16_jpn.fxfont 16 > /dev/null
  python3 unifont_hex_to_binary.py unifont_t-17.0.04.hex font16_cht.fxfont 16 > /dev/null
  python3 unifont_hex_to_binary.py merged12.hex font12.fxfont 12 > /dev/null
  rm -f merged12.hex wenquanyi.hex unifont12.hex
  mkdir -p ../../pkg/fxdata && mv font*.fxfont ../../pkg/fxdata/ )

echo "== the modern UI's improved icons (config/fxdata/ui_icons -> fxdata/ui_icons)"
mkdir -p pkg/fxdata/ui_icons
cp -r config/fxdata/ui_icons/. pkg/fxdata/ui_icons/

echo "== Endless Mode stub level"
mkdir -p pkg/levels/endless
find levels/endless -maxdepth 1 -type f ! -name '*.txt' -exec cp {} pkg/levels/endless/ \;

# The release job only needs an intermediate file. Run the same install
# rules CPack uses, then let the artifact transfer compress the tar once.
if [[ $PART == win32 ]]; then
  echo "== stage for setup"
  stage=$(mktemp -d "$PWD/out/release.XXXXXXXX")
  trap 'rm -rf -- "$stage"' EXIT
  cmake --install out --prefix "$stage" > /dev/null
  mkdir -p "$(dirname "$OUTPUT")"
  tar -cf "$OUTPUT" -C "$stage" .
  exit 0
fi

echo "== package"
rm -f pkg/keeperfx-*.7z
cmake --build out --target package > /dev/null
mkdir -p "$(dirname "$OUTPUT")"
mv pkg/keeperfx-*.7z "$OUTPUT"
ls -la "$OUTPUT"
