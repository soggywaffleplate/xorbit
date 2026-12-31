#!/usr/bin/env bash
# Builds XORBIT's package (.fwsc) from this repository, as its maker builds it: fm1-base at a pinned commit with its
# felucca-bsp, the one patch in app/tools/fm1-base-patches, and the Terminus pixel font.
#   ./build.sh --release 1.0.1      ->  build/xorbit-1.0.1.fwsc
# GitHub runs it on a version tag (.github/workflows/release.yml, the Firmware Hub's shared fm1-build workflow), which
# signs the package: the hub then shows "Built from source on GitHub". It needs JieLi's Linux toolchain
# ($JIELI_TOOLCHAIN) and the AC79 SDK ($AC79_SDK), which that workflow provides, plus python3 with Pillow and git.
set -euo pipefail
FM1_BASE=https://github.com/charlesvestal/fm1-base.git
FM1_BASE_COMMIT=146c05cbfff401566e0d139177ea7a2c774a7b0a   # (MPL-2.0; its submodule bsp: felucca-bsp)
BSP_COMMIT=eb01a61b0a0fb0a356aadd34838ae6f215f1654b

here="$(cd "$(dirname "$0")" && pwd)"
ver=""
while [ $# -gt 0 ]; do
    case "$1" in
        --release) ver="${2:-}"; shift 2 ;;
        *) echo "usage: ./build.sh --release X.Y.Z"; exit 1 ;;
    esac
done
[[ "$ver" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || { echo "build.sh: --release X.Y.Z (got '$ver')"; exit 1; }
have="$(sed -n 's/^#define XORBIT_VERSION "\([^"]*\)".*/\1/p' "$here/app/app.h")"
[ "$have" = "$ver" ] || { echo "build.sh: app/app.h says $have, the tag says $ver"; exit 1; }
: "${JIELI_TOOLCHAIN:?the JieLi Linux toolchain: set JIELI_TOOLCHAIN}"

src="$here/build/src"
mkdir -p "$here/build"
if [ ! -d "$src/fm1-base/.git" ]; then
    git clone --quiet "$FM1_BASE" "$src/fm1-base"
fi
git -C "$src/fm1-base" checkout --quiet "$FM1_BASE_COMMIT"
git -C "$src/fm1-base" submodule update --init --quiet bsp
[ "$(git -C "$src/fm1-base/bsp" rev-parse HEAD)" = "$BSP_COMMIT" ] || { echo "build.sh: bsp is not at $BSP_COMMIT"; exit 1; }
git -C "$src/fm1-base/bsp" checkout --quiet -- .                       # (a second run: the patches again on clean files)
for p in "$here"/app/tools/fm1-base-patches/bsp-*.patch; do
    git -C "$src/fm1-base/bsp" apply "$p"
    echo "patched bsp: $(basename "$p")"
done

export X0X_FONTSET=terminus                                            # (the pixel font every screen is drawn in)
( cd "$src/fm1-base" && python3 tools/build.py "$here/app" --release "$ver" --no-ble )
cp "$here/app/build/xorbit-$ver.fwsc" "$here/build/xorbit-$ver.fwsc"
sha256sum "$here/build/xorbit-$ver.fwsc"
