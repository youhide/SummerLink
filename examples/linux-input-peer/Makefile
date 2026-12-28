CC ?= cc
CFLAGS ?= -std=c11 -Wall -Wextra -Werror -pedantic -O2
ROOT := ../..
OUT := $(ROOT)/build/linux-input-peer
SOURCES := main.c $(addprefix $(ROOT)/src/,summerlink.c session.c game.c pacing.c provision.c auth.c lan.c remote.c crypto_gcm_openssl.c relay.c)
all: $(OUT)
$(OUT): $(SOURCES) $(wildcard $(ROOT)/src/*.h)
	mkdir -p $(ROOT)/build
	$(CC) $(CFLAGS) -I$(ROOT)/src $(SOURCES) -lcrypto -o $@
.PHONY: all
