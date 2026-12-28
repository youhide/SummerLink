.DEFAULT_GOAL := all
ifndef N64_INST
$(error N64_INST must point to an official libdragon installation)
endif
ifndef PARTY_PORT
$(error Set PARTY_PORT explicitly)
endif
BUILD_DIR = build
include $(N64_INST)/include/n64.mk
N64_ROM_TITLE = "SummerLink Party"
N64_CFLAGS += -I../../src -DPARTY_PORT=$(PARTY_PORT)
ifeq ($(PARTY_HEADLESS),1)
N64_CFLAGS += -DSL_PARTY_HEADLESS=1
endif
ifeq ($(PARTY_SELFTEST),1)
N64_CFLAGS += -DSL_PARTY_SELFTEST=1
else ifeq ($(PARTY_GOPHER_USB),1)
ifndef PARTY_SESSION
$(error Specify fresh nonzero PARTY_SESSION as a C integer literal)
endif
N64_CFLAGS += -DSL_PARTY_GOPHER_USB=1 -DPARTY_SESSION=$(PARTY_SESSION)
else
$(error Select PARTY_SELFTEST=1 or PARTY_GOPHER_USB=1 for virtual-only testing)
endif
all: summerlink_party.z64
.PHONY: FORCE all clean
FORCE:
$(BUILD_DIR)/config.stamp: FORCE
	@mkdir -p $(BUILD_DIR)
	@printf '%s\n' "PARTY_PORT=$(PARTY_PORT) PARTY_HEADLESS=$(PARTY_HEADLESS) PARTY_SELFTEST=$(PARTY_SELFTEST) PARTY_GOPHER_USB=$(PARTY_GOPHER_USB) PARTY_SESSION=$(PARTY_SESSION)" > $@.tmp
	@cmp -s $@.tmp $@ && rm $@.tmp || mv $@.tmp $@
$(BUILD_DIR)/main.o: $(BUILD_DIR)/config.stamp
$(BUILD_DIR)/party_game.o: ../../src/party_game.c
	@mkdir -p $(BUILD_DIR)
	$(N64_CC) $(N64_CFLAGS) -MMD -MP -c $< -o $@
$(BUILD_DIR)/summerlink_party.elf: $(BUILD_DIR)/main.o $(BUILD_DIR)/party_game.o
summerlink_party.z64: N64_ROM_TITLE="SummerLink Party"
clean:
	rm -rf $(BUILD_DIR) summerlink_party.z64
-include $(wildcard $(BUILD_DIR)/*.d)
