TOOLCHAIN_BIN ?= /home/t113/Tina-Linux/prebuilt/gcc/linux-x86/arm/toolchain-sunxi-musl/toolchain/bin
CROSS         ?= $(TOOLCHAIN_BIN)/arm-openwrt-linux-muslgnueabi-
CC             := $(CROSS)gcc
STRIP          := $(CROSS)strip

SDK_DIR := ../sdk_deploy
CFLAGS  := -Os -I$(SDK_DIR)/include
LIBS    := $(SDK_DIR)/lib/libtuya_recipe_sdk_strip.a -lpthread -lm -lstdc++

TARGET := tuya_recipe_demo

.PHONY: all clean

all: $(TARGET)

$(TARGET): main.c $(SDK_DIR)/lib/libtuya_recipe_sdk_strip.a
	$(CC) $(CFLAGS) $< -Wl,--start-group $(LIBS) -Wl,--end-group -o $@
	$(STRIP) $@

clean:
	rm -f $(TARGET)
