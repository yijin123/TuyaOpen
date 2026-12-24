#!/bin/sh
# Build libtuyaos_tkl.a from this TuyaOpen source tree (LINUX / T113).
set -e

PROJECT_ROOT=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
OPEN_ROOT=$(CDPATH= cd -- "$PROJECT_ROOT/../../.." && pwd)
APP_BUILD_DIR="${APP_BUILD_DIR:-$PROJECT_ROOT/.build}"
PLATFORM_OBJ_DIR="${PLATFORM_OBJ_DIR:-$OPEN_ROOT/platform/LINUX/build/CMakeFiles/recipe_sdk.dir}"
BOARD_LIB="${BOARD_LIB:-$APP_BUILD_DIR/lib/libT113.a}"
TOOLCHAIN_BIN="${T113_TOOLCHAIN_ROOT:-/home/t113/Tina-Linux/prebuilt/gcc/linux-x86/arm/toolchain-sunxi-musl/toolchain}/bin"
AR="${AR:-$TOOLCHAIN_BIN/arm-openwrt-linux-muslgnueabi-gcc-ar}"
STRIP="${STRIP:-$TOOLCHAIN_BIN/arm-openwrt-linux-muslgnueabi-strip}"
PYTHON="${PYTHON:-python3}"
OUT_DIR="${OUT_DIR:-$PROJECT_ROOT/sdk_deploy/lib}"
OUT_LIB="${OUT_LIB:-$OUT_DIR/libtuyaos_tkl.a}"
STAGE_DIR="${STAGE_DIR:-$OUT_DIR/.tkl_stage.$$}"

if [ "${SKIP_BUILD:-0}" != "1" ]; then
    (cd "$PROJECT_ROOT" && "$PYTHON" ../../../tos.py build)
fi

if [ ! -d "$PLATFORM_OBJ_DIR" ]; then
    echo "Platform objects not found: $PLATFORM_OBJ_DIR" >&2
    exit 1
fi
if [ ! -f "$BOARD_LIB" ]; then
    echo "Board library not found: $BOARD_LIB" >&2
    exit 1
fi
if [ ! -x "$AR" ]; then
    echo "ARM archiver not found: $AR" >&2
    exit 1
fi

rm -rf "$STAGE_DIR"
mkdir -p "$STAGE_DIR" "$OUT_DIR"

# TKL adapter objects. glibc_compat.c.o is a glibc-only shim and not part of
# the TKL archive (it is empty on musl targets).
find "$PLATFORM_OBJ_DIR" -name '*.o' -type f | while read -r obj; do
    [ "$(basename "$obj")" = "glibc_compat.c.o" ] && continue
    cp "$obj" "$STAGE_DIR/$(basename "$obj")"
done

# board_register_hardware from the T113 board component.
(cd "$STAGE_DIR" && "$AR" x "$BOARD_LIB" board_com_api.c.o)

rm -f "$OUT_LIB"
(cd "$STAGE_DIR" && "$AR" rcs "$OUT_LIB" *.o)

if [ -x "$STRIP" ]; then
    cp -f "$OUT_LIB" "${OUT_LIB%.a}_strip.a"
    "$STRIP" --strip-debug "${OUT_LIB%.a}_strip.a"
fi

rm -rf "$STAGE_DIR"

echo "TKL library built:"
echo "  $OUT_LIB"
if [ -f "${OUT_LIB%.a}_strip.a" ]; then
    echo "  ${OUT_LIB%.a}_strip.a"
fi
echo "  members: $("$AR" t "$OUT_LIB" | wc -l)"
