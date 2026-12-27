CC ?= cc
CFLAGS ?= -std=c11 -Wall -Wextra -Werror -pedantic -O2
BUILD := build
.PHONY: test sanitize clean
test:
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -Isrc src/summerlink.c tests/test.c -o $(BUILD)/test
	$(BUILD)/test
sanitize:
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -g -fsanitize=address,undefined -fno-omit-frame-pointer -Isrc src/summerlink.c tests/test.c -o $(BUILD)/sanitize
	$(BUILD)/sanitize
clean:
	rm -f $(BUILD)/test $(BUILD)/sanitize
