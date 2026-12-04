#!/usr/bin/env bash
# Bouwt OGV Pitch Shifter (VST3 + AU + Standalone) op je Mac.
#
# Gebruik:
#   ./build.sh                  snel: alleen voor deze Mac, zonder LTO (om te testen)
#   ./build.sh --release        voor iedereen: Apple Silicon + Intel, met LTO
#   ./build.sh /pad/naar/JUCE   andere JUCE-map (kan samen met --release)
set -euo pipefail
cd "$(dirname "$0")"
# Dubbelklik-versie van build.sh

RELEASE=0
JUCE_PATH="$HOME/JUCE"
for arg in "$@"; do
  case "$arg" in
    --release) RELEASE=1 ;;
    *)         JUCE_PATH="$arg" ;;
  esac
done

if ! command -v cmake >/dev/null 2>&1; then
  echo "CMake ontbreekt. Installeer het met:  brew install cmake"
  exit 1
fi

if ! xcode-select -p >/dev/null 2>&1; then
  echo "De Xcode Command Line Tools ontbreken. Installeer ze met:  xcode-select --install"
  exit 1
fi

BUILD_DIR="build"
case "$PWD" in
  *"'"*)
    BUILD_DIR="$HOME/Library/Caches/OGVPitchShifter-build"
    echo "==> Let op: je mapnaam bevat een ' -> bouwen in $BUILD_DIR"
    ;;
esac

if [ "$RELEASE" = "1" ]; then
  ARCHS="arm64;x86_64"; LTO=ON
  echo "==> Release-build: Apple Silicon + Intel, met LTO (dit duurt een tijdje)"
else
  ARCHS="$(uname -m)"; LTO=OFF
  echo "==> Snelle build: alleen $ARCHS, zonder LTO"
fi

cmake -S . -B "$BUILD_DIR" \
  -DCMAKE_BUILD_TYPE=Release \
  -DJUCE_DIR="$JUCE_PATH" \
  -DCMAKE_OSX_ARCHITECTURES="$ARCHS" \
  -DOGVPS_LTO="$LTO"

echo "==> Bouwen"
cmake --build "$BUILD_DIR" --config Release -j "$(sysctl -n hw.ncpu)"

echo ""
echo "==> DSP-test"
"$BUILD_DIR/render_test" || { echo "DSP-test mislukt!"; exit 1; }

echo ""
echo "Klaar! De plugin staat nu hier:"
echo "  VST3: ~/Library/Audio/Plug-Ins/VST3/OGV Pitch Shifter.vst3"
echo "  AU:   ~/Library/Audio/Plug-Ins/Components/OGV Pitch Shifter.component"
echo "  App:  $BUILD_DIR/OGVPitchShifter_artefacts/Release/Standalone/OGV Pitch Shifter.app"
echo ""
echo "FL Studio: Options > Manage plugins > Find more plugins, dan staat hij onder Effects."
echo "Logic ziet hem niet? Draai dan:  killall -9 AudioComponentRegistrar"
read -n 1 -s -r -p "Druk op een toets om dit venster te sluiten..."
