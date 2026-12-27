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
	$(CC) $(CFLAGS) -Isrc src/summerlink.c src/session.c src/host.c tests/host_test.c -o $(BUILD)/host-test
	$(BUILD)/host-test
	$(CC) $(CFLAGS) -Isrc src/summerlink.c src/session.c src/host.c src/game.c src/lan.c tests/game_test.c -o $(BUILD)/game-test
	$(BUILD)/game-test
	$(CC) $(CFLAGS) -Isrc src/summerlink.c src/lan.c tests/lan_test.c -o $(BUILD)/lan-test
	$(BUILD)/lan-test
	$(CC) $(CFLAGS) -Isrc src/summerlink.c src/session.c src/cart.c tests/cart_test.c -o $(BUILD)/cart-test
	$(BUILD)/cart-test
	$(CC) $(CFLAGS) -Isrc src/summerlink.c src/session.c src/game.c src/lan.c src/pacing.c tests/pacing_test.c -o $(BUILD)/pacing-test
	$(BUILD)/pacing-test
	$(CC) $(CFLAGS) -Isrc src/provision.c tests/provision_test.c -o $(BUILD)/provision-test
	$(BUILD)/provision-test
sanitize:
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) $(SANITIZE) -Isrc src/summerlink.c tests/test.c -o $(BUILD)/sanitize
	$(BUILD)/sanitize
	$(CC) $(CFLAGS) $(SANITIZE) -Isrc src/summerlink.c src/session.c tests/session_test.c -o $(BUILD)/session-sanitize
	$(BUILD)/session-sanitize
	$(CC) $(CFLAGS) $(SANITIZE) -Isrc src/summerlink.c src/session.c src/host.c tests/host_test.c -o $(BUILD)/host-sanitize
	$(BUILD)/host-sanitize
	$(CC) $(CFLAGS) $(SANITIZE) -Isrc src/summerlink.c src/session.c src/host.c src/game.c src/lan.c tests/game_test.c -o $(BUILD)/game-sanitize
	$(BUILD)/game-sanitize
	$(CC) $(CFLAGS) $(SANITIZE) -Isrc src/summerlink.c src/lan.c tests/lan_test.c -o $(BUILD)/lan-sanitize
	$(BUILD)/lan-sanitize
	$(CC) $(CFLAGS) $(SANITIZE) -Isrc src/summerlink.c src/session.c src/cart.c tests/cart_test.c -o $(BUILD)/cart-sanitize
	$(BUILD)/cart-sanitize
	$(CC) $(CFLAGS) $(SANITIZE) -Isrc src/summerlink.c src/session.c src/game.c src/lan.c src/pacing.c tests/pacing_test.c -o $(BUILD)/pacing-sanitize
	$(BUILD)/pacing-sanitize
	$(CC) $(CFLAGS) $(SANITIZE) -Isrc src/provision.c tests/provision_test.c -o $(BUILD)/provision-sanitize
	$(BUILD)/provision-sanitize
clean:
	rm -f $(BUILD)/test $(BUILD)/sanitize $(BUILD)/session-test $(BUILD)/session-sanitize $(BUILD)/host-test $(BUILD)/host-sanitize $(BUILD)/game-test $(BUILD)/game-sanitize $(BUILD)/lan-test $(BUILD)/lan-sanitize $(BUILD)/cart-test $(BUILD)/cart-sanitize $(BUILD)/pacing-test $(BUILD)/pacing-sanitize $(BUILD)/provision-test $(BUILD)/provision-sanitize
