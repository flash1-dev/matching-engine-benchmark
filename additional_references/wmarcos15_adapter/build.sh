#!/usr/bin/env bash
# Build wmarcos15_adapter.so. Clones wmarcos15/OrderBook at the v3.0.0 release
# into third_party/wmarcos15_orderbook/ and compiles its two source files with
# this adapter into wmarcos15_adapter.so at the harness repo root.
#
# No source patch is needed.
#
# Override:
#   ME_WMARCOS15_SRC=/path/to/existing/OrderBook-checkout
set -euo pipefail

DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO="$(cd "$DIR/../.." && pwd)"
TP="$REPO/third_party"
mkdir -p "$TP"

WMARCOS15_URL="https://github.com/wmarcos15/OrderBook.git"
WMARCOS15_REF="266bd6406aa49b19457115ff7defe66cdb1b0ecb"

if [ -n "${ME_WMARCOS15_SRC:-}" ]; then
    SRC="$ME_WMARCOS15_SRC"
else
    SRC="$TP/wmarcos15_orderbook"
    if [ ! -d "$SRC/.git" ]; then
        git clone --quiet "$WMARCOS15_URL" "$SRC"
    fi
    git -C "$SRC" fetch --quiet origin "$WMARCOS15_REF" 2>/dev/null \
        || git -C "$SRC" fetch --quiet origin 2>/dev/null \
        || true
    git -C "$SRC" reset --hard --quiet "$WMARCOS15_REF"
fi

g++ -std=c++20 -O3 -DNDEBUG -march=native -fPIC -shared \
    -I "$REPO/api" \
    -I "$SRC/src/lib" \
    "$DIR/wmarcos15_adapter.cpp" \
    "$SRC/src/lib/orderbook.cpp" \
    "$SRC/src/lib/trade.cpp" \
    -o "$REPO/wmarcos15_adapter.so"

echo "built: wmarcos15_adapter.so"
