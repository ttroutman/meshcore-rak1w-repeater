#!/bin/sh
# Bench tests for late re-sends, GPS time and GPS sleep, run on the Mac against the real MeshCore source.
# Usage: firmware/tests/run.sh [tag]      (default tag: repeater-v1.19.0)
# Builds "stock" (every patch except 0004, 0005 and 0006) and "patched" (all) in a temporary folder.
# Does not touch firmware/MeshCore or firmware/out. Needs clang++ and firmware/build.sh run once for libraries.
set -eu
TAG="${1:-repeater-v1.19.0}"
HERE="$(cd "$(dirname "$0")" && pwd)"
SRC="$HERE/../MeshCore"
DEPS="$SRC/.pio/libdeps/RAK_3401_repeater"
LIB="$DEPS/RadioLib/src"
NMEA="$DEPS/MicroNMEA/src"
GNSS="$DEPS/SparkFun u-blox GNSS Arduino Library/src"
for lib in "$LIB" "$NMEA" "$GNSS"; do
  [ -d "$lib" ] || { echo "missing $lib: run firmware/build.sh once first"; exit 1; }
done
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT
for v in stock patched; do
  mkdir "$TMP/$v"
  git -C "$SRC" archive "$TAG" | tar -x -C "$TMP/$v"
  for p in "$HERE"/../patches/*.patch; do
    case "$v:$(basename "$p")" in stock:0004-*|stock:0005-*|stock:0006-*) continue ;; esac
    (cd "$TMP/$v" && git apply "$p")
  done
done
cd "$HERE"
RL="-DLORA_SF=7 -DRADIOLIB_STATIC_ONLY=1 -DRADIOLIB_GODMODE=1 -include shim.h"
failed=0
for v in stock patched; do
  D="$TMP/$v"; F=""; [ "$v" = patched ] && F="-DPATCHED"
  CORE="$D/src/Dispatcher.cpp $D/src/Packet.cpp $D/src/helpers/StaticPoolPacketManager.cpp"
  WRAP="$D/src/helpers/radiolib/RadioLibWrappers.cpp $LIB/protocols/PhysicalLayer/PhysicalLayer.cpp $LIB/utils/Utils.cpp"
  INC="-I $D/src -I $D/test/mocks"
  clang++ -std=c++17 -w $F $INC dispatcher_test.cpp $CORE -o "$TMP/disp_$v"
  clang++ -std=c++17 -O1 -w $F $RL $INC -I "$LIB" chain_test.cpp $WRAP $CORE -o "$TMP/chain_$v"
  clang++ -std=c++17 -O1 -w $F $RL $INC -I "$LIB" agc_test.cpp $WRAP $CORE -o "$TMP/agc_$v"
  clang++ -std=c++17 -O1 $F -DRAK_3401 -include cctype $INC -I gps_mocks -I "$NMEA" -I "$GNSS" \
    gps_test.cpp "$NMEA/MicroNMEA.cpp" -o "$TMP/gps_$v"
  for t in disp chain agc gps; do
    echo "== $t, $v =="
    "$TMP/${t}_$v" || failed=1
  done
done
clang++ -std=c++17 -O1 -w $RL -I "$TMP/patched/src" -I "$TMP/patched/test/mocks" -I "$LIB" wrapper_test.cpp \
  "$TMP/patched/src/helpers/radiolib/RadioLibWrappers.cpp" "$LIB/protocols/PhysicalLayer/PhysicalLayer.cpp" "$LIB/utils/Utils.cpp" -o "$TMP/wrap"
echo "== wrapper, patched =="
"$TMP/wrap" || failed=1
[ $failed = 0 ] && echo "ALL TESTS PASSED" || { echo "SOME TESTS FAILED"; exit 1; }
