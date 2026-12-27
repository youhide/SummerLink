.DEFAULT_GOAL := all
ifndef N64_INST
$(error N64_INST must point to an official libdragon installation)
endif
BUILD_DIR = build
include $(N64_INST)/include/n64.mk
N64_ROM_TITLE = "SummerLink Input Demo"
N64_CFLAGS += -I../../src -DSUMMERLINK_PLAYER=$(PLAYER) -DSUMMERLINK_SESSION=$(SESSION)
PLAYER ?= 0
SESSION ?= 0xcafe1234ULL
all: summerlink_demo.z64
$(BUILD_DIR)/summerlink.o: ../../src/summerlink.c
	@mkdir -p $(BUILD_DIR)
	$(N64_CC) $(N64_CFLAGS) -c $< -o $@
$(BUILD_DIR)/session.o: ../../src/session.c
	@mkdir -p $(BUILD_DIR)
	$(N64_CC) $(N64_CFLAGS) -c $< -o $@
$(BUILD_DIR)/game.o: ../../src/game.c
	@mkdir -p $(BUILD_DIR)
	$(N64_CC) $(N64_CFLAGS) -c $< -o $@
$(BUILD_DIR)/summerlink_demo.elf: $(BUILD_DIR)/main.o $(BUILD_DIR)/summerlink.o $(BUILD_DIR)/session.o $(BUILD_DIR)/game.o
summerlink_demo.z64: N64_ROM_TITLE="SummerLink Input Demo"
clean:
	rm -rf $(BUILD_DIR) summerlink_demo.z64
.PHONY: all clean
