CC ?= cc
CFLAGS ?= -std=c11 -Wall -Wextra -Werror -pedantic -O2
SANITIZE := -g -fsanitize=address,undefined -fno-omit-frame-pointer
BUILD := build
.PHONY: test sanitize clean
test:
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -Isrc src/summerlink.c tests/test.c -o $(BUILD)/test
	$(BUILD)/test
	$(CC) $(CFLAGS) -Isrc src/summerlink.c src/session.c tests/session_test.c -o $(BUILD)/session-test
	$(BUILD)/session-test
sanitize:
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) $(SANITIZE) -Isrc src/summerlink.c tests/test.c -o $(BUILD)/sanitize
	$(BUILD)/sanitize
	$(CC) $(CFLAGS) $(SANITIZE) -Isrc src/summerlink.c src/session.c tests/session_test.c -o $(BUILD)/session-sanitize
	$(BUILD)/session-sanitize
clean:
	rm -f $(BUILD)/test $(BUILD)/sanitize $(BUILD)/session-test $(BUILD)/session-sanitize
