.DEFAULT_GOAL := all
ifndef N64_INST
$(error N64_INST must point to an official libdragon installation)
endif
BUILD_DIR = build
include $(N64_INST)/include/n64.mk
N64_ROM_TITLE = "SummerLink Input"
N64_CFLAGS += -I../../src -DSUMMERLINK_PLAYER=$(PLAYER) -DSUMMERLINK_SESSION=$(SESSION) -DSUMMERLINK_LOOKAHEAD=$(LOOKAHEAD)
PLAYER ?= 0
SESSION ?= 0xcafe1234ULL
LOOKAHEAD ?= 2
all: summerlink_demo.z64
# Configuration changes must rebuild main.o even without a clean build.
.PHONY: FORCE
FORCE:
$(BUILD_DIR)/config.stamp: FORCE
	@mkdir -p $(BUILD_DIR)
	@printf '%s\n' "PLAYER=$(PLAYER)" "SESSION=$(SESSION)" "LOOKAHEAD=$(LOOKAHEAD)" > $@.tmp
	@cmp -s $@.tmp $@ && rm $@.tmp || mv $@.tmp $@
$(BUILD_DIR)/main.o: $(BUILD_DIR)/config.stamp
$(BUILD_DIR)/summerlink.o: ../../src/summerlink.c
	@mkdir -p $(BUILD_DIR)
	$(N64_CC) $(N64_CFLAGS) -MMD -MP -c $< -o $@
$(BUILD_DIR)/session.o: ../../src/session.c
	@mkdir -p $(BUILD_DIR)
	$(N64_CC) $(N64_CFLAGS) -MMD -MP -c $< -o $@
$(BUILD_DIR)/game.o: ../../src/game.c
	@mkdir -p $(BUILD_DIR)
	$(N64_CC) $(N64_CFLAGS) -MMD -MP -c $< -o $@
$(BUILD_DIR)/cart.o: ../../src/cart.c
	@mkdir -p $(BUILD_DIR)
	$(N64_CC) $(N64_CFLAGS) -MMD -MP -c $< -o $@
$(BUILD_DIR)/pacing.o: ../../src/pacing.c
	@mkdir -p $(BUILD_DIR)
	$(N64_CC) $(N64_CFLAGS) -MMD -MP -c $< -o $@
$(BUILD_DIR)/input_hook.o: ../../src/input_hook.c
	@mkdir -p $(BUILD_DIR)
	$(N64_CC) $(N64_CFLAGS) -MMD -MP -c $< -o $@
$(BUILD_DIR)/summerlink_demo.elf: $(BUILD_DIR)/main.o $(BUILD_DIR)/summerlink.o $(BUILD_DIR)/session.o $(BUILD_DIR)/game.o $(BUILD_DIR)/cart.o $(BUILD_DIR)/pacing.o $(BUILD_DIR)/input_hook.o
summerlink_demo.z64: N64_ROM_TITLE="SummerLink Input"
clean:
	rm -rf $(BUILD_DIR) summerlink_demo.z64
.PHONY: all clean

-include $(wildcard $(BUILD_DIR)/*.d)
