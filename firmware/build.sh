#!/bin/sh
# Build the patched MeshCore repeater firmware for the RAK3401 1W.
# Usage: firmware/build.sh [tag]      (default tag: repeater-v1.19.0)
# Needs: git, PlatformIO (`uv tool install --python 3.12 platformio`)
set -eu
TAG="${1:-repeater-v1.19.0}"
HERE="$(cd "$(dirname "$0")" && pwd)"
SRC="$HERE/MeshCore"
if [ ! -d "$SRC/.git" ]; then
  git clone --depth 1 --branch "$TAG" https://github.com/meshcore-dev/MeshCore.git "$SRC"
fi
cd "$SRC"
# a shallow clone only has the version it was made with; fetch any other one
git rev-parse -q --verify "refs/tags/$TAG" >/dev/null || git fetch -q --depth 1 origin tag "$TAG"
# start clean: undo the last build's patches, including files they added
git checkout -q -- . && git clean -fdq && git checkout -q "$TAG"
for p in "$HERE"/patches/*.patch; do
  echo "applying $(basename "$p")"
  git apply "$p"
done
pio run -e RAK_3401_repeater
mkdir -p "$HERE/out"
cp .pio/build/RAK_3401_repeater/firmware.zip "$HERE/out/RAK_3401_repeater-$TAG-patched.zip"
echo "built $HERE/out/RAK_3401_repeater-$TAG-patched.zip"
