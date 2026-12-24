#!/bin/sh
# Package the Recipe SDK from a successful platform build.
set -e

PROJECT_ROOT=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
BUILD_DIR="${RECIPE_SDK_BUILD_DIR:-$PROJECT_ROOT/.build}"
PLATFORM_BUILD_DIR="${PLATFORM_BUILD_DIR:-$PROJECT_ROOT/../../../platform/LINUX/build}"
PLATFORM_TARGET="${PLATFORM_TARGET:-recipe_sdk}"
PLATFORM_OBJ_DIR="${PLATFORM_OBJ_DIR:-$PLATFORM_BUILD_DIR/CMakeFiles/$PLATFORM_TARGET.dir}"
LVGL_LIB="${LVGL_LIB:-}"
LVGL_OBJ_DIR="${LVGL_OBJ_DIR:-}"
DEPLOY_DIR="${DEPLOY_DIR:-$PROJECT_ROOT/sdk_deploy}"
STAGE_DIR="${STAGE_DIR:-$DEPLOY_DIR/.stage.$$}"
ALL_OBJ_DIR="$STAGE_DIR/all"

APP_LIB="$BUILD_DIR/lib/libtuyaapp.a"
CORE_LIB="$BUILD_DIR/lib/libtuyaopen.a"

# Newer builds can keep the platform build tree under the source root recorded
# in build_param.cmake. Preserve an explicit PLATFORM_OBJ_DIR when supplied.
if [ -z "${PLATFORM_OBJ_DIR:-}" ] || [ ! -d "$PLATFORM_OBJ_DIR" ]; then
    PLATFORM_OBJ_DIR="$PLATFORM_BUILD_DIR/CMakeFiles/$PLATFORM_TARGET.dir"
fi
if [ ! -d "$PLATFORM_OBJ_DIR" ] && [ -f "$BUILD_DIR/build/build_param.cmake" ]; then
    OPEN_ROOT=$(sed -n 's/^set(OPEN_ROOT "\(.*\)")/\1/p' "$BUILD_DIR/build/build_param.cmake")
    if [ -n "$OPEN_ROOT" ] && [ -d "$OPEN_ROOT/platform/LINUX/build/CMakeFiles/$PLATFORM_TARGET.dir" ]; then
        PLATFORM_OBJ_DIR="$OPEN_ROOT/platform/LINUX/build/CMakeFiles/$PLATFORM_TARGET.dir"
        echo "Using platform objects from OPEN_ROOT: $PLATFORM_OBJ_DIR"
    fi
fi

if [ ! -f "$APP_LIB" ] || [ ! -f "$CORE_LIB" ]; then
    echo "Build recipe_sdk first: cd $PROJECT_ROOT && tos.py build"
    exit 1
fi

if [ ! -d "$PLATFORM_OBJ_DIR" ]; then
    echo "Platform objects not found: $PLATFORM_OBJ_DIR"
    echo "Set PLATFORM_BUILD_DIR and PLATFORM_TARGET for another platform build."
    exit 1
fi

rm -rf "$STAGE_DIR"
mkdir -p "$DEPLOY_DIR/include" "$DEPLOY_DIR/lib" "$ALL_OBJ_DIR"

# Application objects, excluding the demo main used only for build validation.
mkdir -p "$STAGE_DIR/app"
(cd "$STAGE_DIR/app" && ar x "$APP_LIB")
rm -f "$STAGE_DIR/app/sdk_demo_main.c.o"
for obj in "$STAGE_DIR/app"/*.o; do
    [ -f "$obj" ] || continue
    cp "$obj" "$ALL_OBJ_DIR/app__$(basename "$obj")"
done

# Core + component aggregate library.
mkdir -p "$STAGE_DIR/core"
(cd "$STAGE_DIR/core" && ar x "$CORE_LIB")
for obj in "$STAGE_DIR/core"/*.o; do
    [ -f "$obj" ] || continue
    cp "$obj" "$ALL_OBJ_DIR/core__$(basename "$obj")"
done

# LINUX platform adapter objects (TKL, WiFi, KV, network, etc.).
find "$PLATFORM_OBJ_DIR" -name '*.o' -type f | while read -r obj; do
    cp "$obj" "$ALL_OBJ_DIR/plat__$(basename "$obj")"
done

# LVGL9 is already part of libtuyaopen when CONFIG_ENABLE_LIBLVGL=y.
# Only merge a separate LVGL archive/objects when the core archive does not
# already provide LVGL symbols.
if ! nm -g --defined-only "$CORE_LIB" 2>/dev/null | grep -q ' lv_init$'; then
    if [ -n "$LVGL_LIB" ] && [ -f "$LVGL_LIB" ]; then
        mkdir -p "$STAGE_DIR/lvgl"
        (cd "$STAGE_DIR/lvgl" && ar x "$LVGL_LIB")
        for obj in "$STAGE_DIR/lvgl"/*.o; do
            [ -f "$obj" ] || continue
            cp "$obj" "$ALL_OBJ_DIR/lvgl__$(basename "$obj")"
        done
    elif [ -d "$LVGL_OBJ_DIR" ]; then
        find "$LVGL_OBJ_DIR" -name '*.o' -type f | while read -r obj; do
            cp "$obj" "$ALL_OBJ_DIR/lvgl__$(basename "$obj")"
        done
    fi
fi

rm -f "$DEPLOY_DIR/lib/libtuya_recipe_sdk.a"
ar rcs "$DEPLOY_DIR/lib/libtuya_recipe_sdk.a" "$ALL_OBJ_DIR"/*.o

TOOLCHAIN_BIN="${T113_TOOLCHAIN_ROOT:-/home/t113/Tina-Linux/prebuilt/gcc/linux-x86/arm/toolchain-sunxi-musl/toolchain}/bin"
STRIP="${STRIP:-$TOOLCHAIN_BIN/arm-openwrt-linux-muslgnueabi-strip}"
ARCHES=$(find "$ALL_OBJ_DIR" -name '*.o' -type f -print0 |
    xargs -0 file 2>/dev/null |
    sed -n 's/.*: ELF \([^,]*\).*/\1/p' |
    sort -u)
if [ "$(printf '%s\n' "$ARCHES" | sed '/^$/d' | wc -l)" -eq 1 ]; then
    case "$ARCHES" in
        *ARM*) STRIP="${STRIP:-$TOOLCHAIN_BIN/arm-openwrt-linux-muslgnueabi-strip}" ;;
        *x86-64*) STRIP="${HOST_STRIP:-strip}" ;;
        *) STRIP="" ;;
    esac
    if [ -n "$STRIP" ] && { command -v "$STRIP" >/dev/null 2>&1 || [ -x "$STRIP" ]; }; then
        cp "$DEPLOY_DIR/lib/libtuya_recipe_sdk.a" "$DEPLOY_DIR/lib/libtuya_recipe_sdk_strip.a"
        "$STRIP" --strip-debug "$DEPLOY_DIR/lib/libtuya_recipe_sdk_strip.a"
    fi
else
    echo "Skipping stripped archive: mixed or unknown object architectures ($ARCHES)"
fi

cp "$PROJECT_ROOT/include/tuya_recipe_sdk.h" "$DEPLOY_DIR/include/"
LVGL_SOURCE_DIR="$PROJECT_ROOT/../../../src/liblvgl/v9"
if [ -d "$LVGL_SOURCE_DIR/lvgl" ]; then
    mkdir -p "$DEPLOY_DIR/include/lvgl9"
    cp -R "$LVGL_SOURCE_DIR/lvgl" "$DEPLOY_DIR/include/lvgl9/"
fi
if [ -d "$LVGL_SOURCE_DIR/conf" ]; then
    cp -R "$LVGL_SOURCE_DIR/conf" "$DEPLOY_DIR/include/lvgl9/"
fi
if [ -d "$LVGL_SOURCE_DIR/port" ]; then
    cp -R "$LVGL_SOURCE_DIR/port" "$DEPLOY_DIR/include/lvgl9/"
fi
if [ -f "$PROJECT_ROOT/src/tuya_config.h.example" ]; then
    cp "$PROJECT_ROOT/src/tuya_config.h.example" "$DEPLOY_DIR/include/tuya_config.h.example"
elif [ -f "$PROJECT_ROOT/src/tuya_config.h" ]; then
    cp "$PROJECT_ROOT/src/tuya_config.h" "$DEPLOY_DIR/include/tuya_config.h.example"
fi

echo "SDK packaged:"

echo "  $DEPLOY_DIR/lib/libtuya_recipe_sdk.a"
if [ -f "$DEPLOY_DIR/lib/libtuya_recipe_sdk_strip.a" ]; then
    echo "  $DEPLOY_DIR/lib/libtuya_recipe_sdk_strip.a"
fi
echo "  $DEPLOY_DIR/include/tuya_recipe_sdk.h"
