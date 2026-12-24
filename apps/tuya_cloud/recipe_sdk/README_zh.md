# Recipe SDK 静态库构建流程

本文记录当前仓库生成 Recipe SDK `.a` 文件的实际流程。打包脚本默认沿用 **LINUX / T113**，同时支持通过环境变量切换平台构建目录和 CMake target；它仍不能替代各平台自身的工具链和显示驱动。

## 1. 流程概览

```text
export.sh
  -> tos.py 配置
  -> tos.py build
       -> 生成 using.config
       -> 准备 LINUX 平台
       -> CMake 配置
       -> Ninja 编译
       -> 生成 libtuyaapp.a、libtuyaopen.a、平台 object 和固件产物
  -> pack_sdk.sh
       -> 解包并收集应用、核心、LINUX 平台 object
       -> 重命名 object，避免同名冲突
       -> 生成 libtuya_recipe_sdk.a
       -> 可选生成 strip 版本
       -> 复制 SDK 头文件
```

`tos.py build` 只负责编译，不会自动执行 `pack_sdk.sh`。因此生成最终 SDK `.a` 必须显式执行打包脚本。

## 2. 前置条件

- 工作区：`/home/t113/TuyaOpen_Git/TuyaOpen`
- 应用目录：`apps/tuya_cloud/recipe_sdk`
- 默认目标：`LINUX / T113`
- T113 交叉工具链默认目录：`/home/t113/Tina-Linux/prebuilt/gcc/linux-x86/arm/toolchain-sunxi-musl/toolchain`
- 默认编译器前缀：`arm-openwrt-linux-muslgnueabi-`
- 需要准备 TuyaOpen 主机工具、Python、CMake、Ninja、归档工具 `ar`。
- 生成 strip 版本时，还需要 T113 工具链中的：
  `arm-openwrt-linux-muslgnueabi-strip`

建议先在仓库根目录初始化环境：

```bash
cd /home/t113/TuyaOpen_Git/TuyaOpen
. ./export.sh
```

`export.sh` 负责准备 SDK Python 环境和主机工具，并设置 `tos.py` 所需的环境变量。T113 工具链由 `platform/LINUX/platform_prepare.py` 检查，编译器由 `platform/LINUX/compiler_setup.cmake` 配置。

如果工具链安装在其他目录，可在编译前覆盖：

```bash
export T113_TOOLCHAIN_ROOT=/path/to/toolchain
export T113_COMPILE_PREX=arm-openwrt-linux-muslgnueabi-
```

## 3. 配置项目

进入 Recipe SDK 目录：

```bash
cd /home/t113/TuyaOpen_Git/TuyaOpen/apps/tuya_cloud/recipe_sdk
```

当前默认配置文件为 `app_default.config`，主要配置包括：

```text
CONFIG_FLASH_FILE_PATH="/data/tuyadb"
CONFIG_ENABLE_WIFI=y
CONFIG_BOARD_CHOICE_T113=y
```

构建前可使用非交互命令查看或修改配置：

```bash
tos.py config list -j
tos.py config get CONFIG_PLATFORM_CHOICE
tos.py config get CONFIG_CHIP_CHOICE
tos.py config get CONFIG_BOARD_CHOICE
```

如需设置配置，优先使用 `tos.py config set`，不要直接手工修改生成的 `.build/cache/using.config`：

```bash
tos.py config set CONFIG_BOARD_CHOICE_T113=y
```

当前 `pack_sdk.sh` 固定查找 `platform/LINUX/build` 和 `recipe_sdk.dir`，因此 SDK 打包要求最终选择为 LINUX 平台、T113 芯片/板卡组合。实际配置名称以仓库当前 Kconfig 输出为准。

## 4. T113 交叉编译

当前仓库已将 Recipe SDK 默认目标设置为 `LINUX / T113`，正常情况下不需要额外传入芯片或板卡参数。完整编译命令如下：

```bash
cd /home/t113/TuyaOpen_Git/TuyaOpen
. ./export.sh
cd apps/tuya_cloud/recipe_sdk
tos.py build
```

编译日志中应看到：

```text
Chip      : T113
Board     : T113
```

如果需要确认配置：

```bash
tos.py config get CONFIG_PLATFORM_CHOICE
tos.py config get CONFIG_CHIP_CHOICE
tos.py config get CONFIG_BOARD_CHOICE
grep -E 'CONFIG_BOARD_CHOICE_T113|CONFIG_CHIP_CHOICE|CONFIG_BOARD_CHOICE=' .build/cache/using.config
```

如果之前使用过 Ubuntu/x86 配置，必须先清理旧构建缓存，再重新交叉编译：

```bash
tos.py clean
rm -rf platform/LINUX/build

tos.py build
```

T113 编译使用外部 Tina-Linux 工具链，目标文件应为 32 位 ARM。可用以下命令检查：

```bash
member=$(ar t .build/lib/libtuyaapp.a | head -1)
ar p .build/lib/libtuyaapp.a "$member" >/tmp/recipe_sdk_member.o
file /tmp/recipe_sdk_member.o
```

输出应包含：

```text
ELF 32-bit LSB relocatable, ARM, EABI5
```

构建过程主要包括：准备 T113 工具链、生成 Kconfig、配置 CMake、运行 Ninja，并输出 T113 固件到 `dist/`。

## 5. 编译中间产物

执行：

```bash
tos.py build
```

构建过程主要包括：

1. 检查构建环境。
2. 根据项目配置生成或更新 `.build/cache/using.config` 和 Kconfig 相关缓存。
3. 下载或准备配置中的平台仓库。
4. 调用平台准备脚本和构建初始化脚本。
5. 运行 CMake 生成构建文件。
6. 运行 Ninja 编译项目。
7. 检查并整理固件输出到应用的 `dist/` 目录。

与 SDK 打包直接相关的中间产物通常包括：

```text
apps/tuya_cloud/recipe_sdk/.build/lib/libtuyaapp.a
apps/tuya_cloud/recipe_sdk/.build/lib/libtuyaopen.a
platform/LINUX/build/CMakeFiles/recipe_sdk.dir/**/*.o
```

其中：

- `libtuyaapp.a`：Recipe SDK 应用源文件形成的应用静态库。
- `libtuyaopen.a`：TuyaOpen 核心及组件聚合静态库。
- `recipe_sdk.dir/**/*.o`：LINUX 平台适配层 object，例如 TKL、WiFi、KV、网络等平台实现。

顶层 CMake 会将应用目标命名为 `tuyaapp`，并将组件和核心目标聚合为 `tuyaopen`；平台 CMake 再使用这些目标完成最终示例/固件链接。

## 6. 打包 SDK `.a`

确认 `tos.py build` 成功后，在 Recipe SDK 目录执行：

```bash
./pack_sdk.sh
```

多平台构建完成后，可通过环境变量指定平台 object 目录、CMake target 和输出目录：

```bash
PLATFORM_BUILD_DIR=/path/to/platform/build \\
PLATFORM_TARGET=recipe_sdk \\
DEPLOY_DIR=/path/to/deploy \\
./pack_sdk.sh
```

当前 `recipe_sdk/app_default.config` 已默认启用 LVGL 9：

```text
CONFIG_ENABLE_LIBLVGL=y
CONFIG_LVGL_VERSION_9=y
```

启用后，LVGL 9 会随 `libtuyaopen.a` 进入最终 SDK，打包脚本会检测 `lv_init` 符号并避免重复合并 LVGL object。

如果平台另行生成了 LVGL 静态库或 object，也可以显式指定；仅当核心库未包含 LVGL 时才会追加：

```bash
LVGL_LIB=/path/to/libv9.a ./pack_sdk.sh
```

如需手动指定 LVGL 9 object 目录：

```bash
LVGL_OBJ_DIR=/path/to/CMakeFiles/v9.dir ./pack_sdk.sh
```

脚本的处理顺序如下：

### 5.1 前置检查

脚本检查以下文件和目录：

```text
.build/lib/libtuyaapp.a
.build/lib/libtuyaopen.a
../../../platform/LINUX/build/CMakeFiles/recipe_sdk.dir
```

如果任一应用/核心库或平台 object 目录不存在，脚本会退出，不会生成 SDK。

### 5.2 收集应用 object

脚本使用 `ar x` 解包 `libtuyaapp.a`，然后排除：

```text
sdk_demo_main.c.o
```

该 object 仅用于构建验证，包含 demo 入口，不应被导出到 SDK。其余应用 object 复制到临时目录，并统一改名为：

```text
app__<原始文件名>
```

### 5.3 收集核心 object

脚本使用 `ar x` 解包 `libtuyaopen.a`，将其中 object 复制并改名为：

```text
core__<原始文件名>
```

### 5.4 收集 LINUX 平台 object

脚本递归查找：

```text
platform/LINUX/build/CMakeFiles/recipe_sdk.dir/**/*.o
```

并将找到的 object 复制并改名为：

```text
plat__<原始文件名>
```

应用、核心、平台 object 增加前缀是为了避免不同目录中存在同名 `.o` 时互相覆盖。

### 5.5 生成主 SDK 静态库

所有收集到的 object 使用 `ar` 重新归档为：

```text
sdk_deploy/lib/libtuya_recipe_sdk.a
```

### 5.6 生成 strip 版本

脚本优先使用环境变量 `STRIP` 指定的工具；未指定时，默认查找 T113 工具链中的：

```text
/home/t113/Tina-Linux/prebuilt/gcc/linux-x86/arm/toolchain-sunxi-musl/toolchain/bin/arm-openwrt-linux-muslgnueabi-strip
```

如果工具存在且可执行，则复制主库并执行 `--strip-debug`，生成：

```text
sdk_deploy/lib/libtuya_recipe_sdk_strip.a
```

如果找不到 strip 工具，主库仍会生成，但不会生成 strip 版本。可以显式指定：

```bash
STRIP=/path/to/arm-openwrt-linux-muslgnueabi-strip ./pack_sdk.sh
```

### 5.7 复制公开头文件

脚本复制：

```text
include/tuya_recipe_sdk.h -> sdk_deploy/include/tuya_recipe_sdk.h
src/tuya_config.h          -> sdk_deploy/include/tuya_config.h.example
```

## 6. 一键执行命令

从干净的已准备环境开始，最小完整流程是：

```bash
cd /home/t113/TuyaOpen
. ./export.sh

cd /home/t113/TuyaOpen_Git/TuyaOpen/apps/tuya_cloud/recipe_sdk
tos.py build
./pack_sdk.sh
```

如果需要同时生成 strip 版本并使用指定工具链：

```bash
STRIP=/path/to/arm-openwrt-linux-muslgnueabi-strip ./pack_sdk.sh
```

## 7. 最终产物

成功后主要目录为：

```text
apps/tuya_cloud/recipe_sdk/sdk_deploy/
├── include/
│   ├── tuya_recipe_sdk.h
│   └── tuya_config.h.example
└── lib/
    ├── libtuya_recipe_sdk.a
    └── libtuya_recipe_sdk_strip.a   # strip 工具可用时生成
```

可用以下命令确认产物：

```bash
find /home/t113/TuyaOpen_Git/TuyaOpen/apps/tuya_cloud/recipe_sdk/sdk_deploy \\
  -maxdepth 2 -type f -print
```

建议至少确认：

```bash
test -f sdk_deploy/lib/libtuya_recipe_sdk.a
test -f sdk_deploy/include/tuya_recipe_sdk.h
```

## 8. `dist/` 与 `sdk_deploy/` 的区别

- `dist/`：`tos.py build` 整理的固件/可执行文件产物目录。
- `sdk_deploy/`：`pack_sdk.sh` 生成的 SDK 头文件和 `.a` 目录。

生成 SDK `.a` 时不应以 `dist/` 是否存在作为判断依据，应检查 `sdk_deploy/lib/`。

## 9. 清理与重新生成

`pack_sdk.sh` 每次执行都会删除并重建整个：

```text
sdk_deploy/
```

因此该目录中的手工文件会被删除。需要重新构建时执行：

```bash
tos.py clean
tos.py build
./pack_sdk.sh
```

如只需要重新打包且 `.build` 与 `platform/LINUX/build` 未被清理，可直接执行：

```bash
./pack_sdk.sh
```

## 10. 当前流程的范围和限制

1. 当前 `pack_sdk.sh` 明确写死 `platform/LINUX/build`，并查找 `recipe_sdk.dir`，因此只适用于当前 LINUX/T113 Recipe SDK 流程。
2. `tos.py build` 不会自动调用 `pack_sdk.sh`，必须手动执行。
3. 打包脚本显式合并 `libtuyaapp.a`、`libtuyaopen.a` 和 LINUX 平台 object，不会自动遍历并合并所有独立第三方 `.a` 库。
4. 实际使用 SDK 时是否还需要额外链接平台库，应以目标工程的链接结果和未解析符号检查为准；仓库当前没有独立的 SDK 消费者工程或自动自包含性检查。
5. `sdk_demo_main.c.o` 被排除，SDK 使用方需要提供自己的应用入口。
6. 本流程只生成本地文件，不包含设备烧录或部署步骤。

## 11. 关键实现文件

```text
/home/t113/TuyaOpen_Git/TuyaOpen/tos.py
/home/t113/TuyaOpen_Git/TuyaOpen/CMakeLists.txt
/home/t113/TuyaOpen_Git/TuyaOpen/tools/cli_command/cli_build.py
/home/t113/TuyaOpen_Git/TuyaOpen/tools/cli_command/cli_config.py
/home/t113/TuyaOpen_Git/TuyaOpen/tools/kconfiglib/CMakeLists.txt
/home/t113/TuyaOpen_Git/TuyaOpen/apps/tuya_cloud/recipe_sdk/CMakeLists.txt
/home/t113/TuyaOpen_Git/TuyaOpen/apps/tuya_cloud/recipe_sdk/app_default.config
/home/t113/TuyaOpen_Git/TuyaOpen/apps/tuya_cloud/recipe_sdk/pack_sdk.sh
/home/t113/TuyaOpen_Git/TuyaOpen/apps/tuya_cloud/recipe_sdk/build_tkl.sh
/home/t113/TuyaOpen_Git/TuyaOpen/apps/tuya_cloud/recipe_sdk/include/tuya_recipe_sdk.h
```

## 12. 单独构建 `libtuyaos_tkl.a`

`pack_sdk.sh` 生成的是聚合库 `libtuya_recipe_sdk.a`；若只需 TKL 平台适配层静态库 `libtuyaos_tkl.a`（用于 CookingMachine 等应用链接），使用 `build_tkl.sh`：

```bash
cd /home/t113/TuyaOpen_Git/TuyaOpen/apps/tuya_cloud/recipe_sdk
./build_tkl.sh
```

脚本流程：

1. 调用 `python3 ../../../tos.py build` 完成平台与板卡编译（可用 `SKIP_BUILD=1` 跳过，仅复用已有 `.build` 与 `platform/LINUX/build`）。
2. 收集 `platform/LINUX/build/CMakeFiles/recipe_sdk.dir` 下的 41 个 TKL 适配层 object，排除仅用于 glibc 的 `glibc_compat.c.o`。
3. 从 `.build/lib/libT113.a` 解出 `board_com_api.c.o`（提供 `board_register_hardware`）。
4. 用 T113 工具链的 `arm-openwrt-linux-muslgnueabi-gcc-ar` 打包为 42 个成员的 `libtuyaos_tkl.a`，并生成 `--strip-debug` 版本。

产物：

```text
sdk_deploy/lib/libtuyaos_tkl.a
sdk_deploy/lib/libtuyaos_tkl_strip.a
```

可用环境变量覆盖路径：`OUT_DIR`、`OUT_LIB`、`APP_BUILD_DIR`、`PLATFORM_OBJ_DIR`、`BOARD_LIB`、`AR`、`STRIP`、`PYTHON`、`T113_TOOLCHAIN_ROOT`。

注意：第 9 节所述 `pack_sdk.sh` 会重建整个 `sdk_deploy/`，因此执行 `pack_sdk.sh` 前请先将 TKL 库通过 `OUT_DIR` 输出到独立目录，或事后重新执行 `build_tkl.sh`。本流程只生成本地文件，不包含设备烧录或部署步骤。
