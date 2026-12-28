CC ?= cc
CFLAGS ?= -std=c11 -Wall -Wextra -Werror -pedantic -O2
SANITIZE := -g -fsanitize=address,undefined -fno-omit-frame-pointer
BUILD := build
CRYPTO_LIBS ?= -lcrypto
.PHONY: check test sanitize test-crypto clean
check: test sanitize
test:
	python3 tests/rom_patch_test.py
	python3 tests/stadium_audit_test.py
	python3 tests/stadium_diagnostic_test.py
	python3 tests/stadium_input_diagnostic_test.py
	python3 tests/stadium_clock_diagnostic_test.py
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -Isrc src/summerlink.c tests/test.c -o $(BUILD)/test
	$(BUILD)/test
	$(CC) $(CFLAGS) -Isrc src/summerlink.c src/session.c tests/session_test.c -o $(BUILD)/session-test
	$(BUILD)/session-test
	$(CC) $(CFLAGS) -Isrc src/summerlink.c src/session.c src/host.c tests/host_test.c -o $(BUILD)/host-test
	$(BUILD)/host-test
	$(CC) $(CFLAGS) -DSL_PARTY_HOST=1 -Isrc src/summerlink.c src/session.c src/host.c src/party_bridge.c src/party_secure.c src/party_game.c src/provision.c tests/host_test.c -o $(BUILD)/party-host-test
	$(BUILD)/party-host-test
	$(CC) $(CFLAGS) -Isrc src/summerlink.c src/session.c src/host.c src/game.c src/lan.c src/provision.c src/auth.c tests/crypto_openssl.c tests/game_test.c $(CRYPTO_LIBS) -o $(BUILD)/game-test
	$(BUILD)/game-test
	$(CC) $(CFLAGS) -Isrc src/summerlink.c src/lan.c tests/lan_test.c -o $(BUILD)/lan-test
	$(BUILD)/lan-test
	$(CC) $(CFLAGS) -Isrc src/summerlink.c src/session.c src/cart.c tests/cart_test.c -o $(BUILD)/cart-test
	$(BUILD)/cart-test
	$(CC) $(CFLAGS) -Isrc src/summerlink.c src/session.c src/game.c src/lan.c src/pacing.c tests/pacing_test.c -o $(BUILD)/pacing-test
	$(BUILD)/pacing-test
	$(CC) $(CFLAGS) -Isrc src/summerlink.c src/session.c src/game.c src/pacing.c src/input_hook.c tests/input_hook_test.c -o $(BUILD)/input-hook-test
	$(BUILD)/input-hook-test
	$(CC) $(CFLAGS) -Isrc src/stadium_clock.c tests/stadium_clock_test.c -o $(BUILD)/stadium-clock-test
	$(BUILD)/stadium-clock-test
	$(CC) $(CFLAGS) -Isrc src/summerlink.c src/session.c src/cart.c src/game.c src/stadium_runtime.c tests/stadium_runtime_test.c -o $(BUILD)/stadium-runtime-test
	$(BUILD)/stadium-runtime-test
	$(CC) $(CFLAGS) -Isrc src/stadium_action.c tests/stadium_action_test.c -o $(BUILD)/stadium-action-test
	$(BUILD)/stadium-action-test
	$(CC) $(CFLAGS) -Isrc -Itests src/stadium_bridge.c src/auth.c src/provision.c src/summerlink.c tests/crypto_openssl.c tests/stadium_bridge_test.c $(CRYPTO_LIBS) -o $(BUILD)/stadium-bridge-test
	$(BUILD)/stadium-bridge-test
	$(CC) $(CFLAGS) -Isrc -Itests -Iadapters/pokemon-stadium adapters/pokemon-stadium/emulator_link.c src/stadium_bridge.c src/remote.c src/relay.c src/crypto_gcm_openssl.c src/summerlink.c src/session.c src/auth.c src/provision.c tests/crypto_openssl.c tests/stadium_action_link_test.c $(CRYPTO_LIBS) -o $(BUILD)/stadium-action-link-test
	$(BUILD)/stadium-action-link-test
	$(CC) $(CFLAGS) -DSL_PHASE_RACE_TEST -Isrc -Itests -Iadapters/pokemon-stadium adapters/pokemon-stadium/emulator_link.c src/stadium_bridge.c src/remote.c src/relay.c src/crypto_gcm_openssl.c src/summerlink.c src/session.c src/auth.c src/provision.c tests/crypto_openssl.c tests/stadium_phase_link_test.c $(CRYPTO_LIBS) -o $(BUILD)/stadium-phase-link-test
	$(BUILD)/stadium-phase-link-test
	$(CC) $(CFLAGS) -Isrc -Itests -Iadapters/pokemon-stadium adapters/pokemon-stadium/emulator_link.c src/stadium_bridge.c src/remote.c src/relay.c src/crypto_gcm_openssl.c src/summerlink.c src/session.c src/auth.c src/provision.c tests/crypto_openssl.c tests/stadium_terminal_test.c $(CRYPTO_LIBS) -o $(BUILD)/stadium-terminal-test
	$(BUILD)/stadium-terminal-test
	$(CC) $(CFLAGS) -Isrc src/provision.c tests/provision_test.c -o $(BUILD)/provision-test
	$(BUILD)/provision-test
	$(CC) $(CFLAGS) -Isrc src/summerlink.c src/provision.c src/lan.c src/auth.c tests/crypto_openssl.c tests/auth_test.c $(CRYPTO_LIBS) -o $(BUILD)/auth-test
	$(BUILD)/auth-test
	$(CC) $(CFLAGS) -Isrc src/summerlink.c src/session.c src/game.c src/lan.c tests/progress_test.c -o $(BUILD)/progress-test
	$(BUILD)/progress-test
	$(CC) $(CFLAGS) -Isrc src/relay.c src/provision.c tests/crypto_openssl.c tests/relay_test.c $(CRYPTO_LIBS) -o $(BUILD)/relay-test
	$(BUILD)/relay-test
	$(CC) $(CFLAGS) -Isrc src/usb_gate.c tests/usb_gate_test.c -o $(BUILD)/usb-gate-test
	$(BUILD)/usb-gate-test
	$(CC) $(CFLAGS) -Isrc src/summerlink.c src/provision.c src/auth.c src/remote.c src/crypto_gcm_openssl.c tests/crypto_openssl.c tests/remote_test.c $(CRYPTO_LIBS) -o $(BUILD)/remote-test
	$(BUILD)/remote-test
	$(CC) $(CFLAGS) -Isrc -Itests src/summerlink.c src/provision.c src/auth.c src/remote.c src/stadium_bridge.c src/crypto_gcm_openssl.c tests/crypto_openssl.c tests/stadium_remote_test.c $(CRYPTO_LIBS) -o $(BUILD)/stadium-remote-test
	$(BUILD)/stadium-remote-test
sanitize:
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) $(SANITIZE) -Isrc src/summerlink.c tests/test.c -o $(BUILD)/sanitize
	$(BUILD)/sanitize
	$(CC) $(CFLAGS) $(SANITIZE) -Isrc src/summerlink.c src/session.c tests/session_test.c -o $(BUILD)/session-sanitize
	$(BUILD)/session-sanitize
	$(CC) $(CFLAGS) $(SANITIZE) -Isrc src/summerlink.c src/session.c src/host.c tests/host_test.c -o $(BUILD)/host-sanitize
	$(BUILD)/host-sanitize
	$(CC) $(CFLAGS) $(SANITIZE) -DSL_PARTY_HOST=1 -Isrc src/summerlink.c src/session.c src/host.c src/party_bridge.c src/party_secure.c src/party_game.c src/provision.c tests/host_test.c -o $(BUILD)/party-host-sanitize
	$(BUILD)/party-host-sanitize
	$(CC) $(CFLAGS) $(SANITIZE) -Isrc src/summerlink.c src/session.c src/host.c src/game.c src/lan.c src/provision.c src/auth.c tests/crypto_openssl.c tests/game_test.c $(CRYPTO_LIBS) -o $(BUILD)/game-sanitize
	$(BUILD)/game-sanitize
	$(CC) $(CFLAGS) $(SANITIZE) -Isrc src/summerlink.c src/lan.c tests/lan_test.c -o $(BUILD)/lan-sanitize
	$(BUILD)/lan-sanitize
	$(CC) $(CFLAGS) $(SANITIZE) -Isrc src/summerlink.c src/session.c src/cart.c tests/cart_test.c -o $(BUILD)/cart-sanitize
	$(BUILD)/cart-sanitize
	$(CC) $(CFLAGS) $(SANITIZE) -Isrc src/summerlink.c src/session.c src/game.c src/lan.c src/pacing.c tests/pacing_test.c -o $(BUILD)/pacing-sanitize
	$(BUILD)/pacing-sanitize
	$(CC) $(CFLAGS) $(SANITIZE) -Isrc src/summerlink.c src/session.c src/game.c src/pacing.c src/input_hook.c tests/input_hook_test.c -o $(BUILD)/input-hook-sanitize
	$(BUILD)/input-hook-sanitize
	$(CC) $(CFLAGS) $(SANITIZE) -Isrc src/stadium_clock.c tests/stadium_clock_test.c -o $(BUILD)/stadium-clock-sanitize
	$(BUILD)/stadium-clock-sanitize
	$(CC) $(CFLAGS) $(SANITIZE) -Isrc src/summerlink.c src/session.c src/cart.c src/game.c src/stadium_runtime.c tests/stadium_runtime_test.c -o $(BUILD)/stadium-runtime-sanitize
	$(BUILD)/stadium-runtime-sanitize
	$(CC) $(CFLAGS) $(SANITIZE) -Isrc src/stadium_action.c tests/stadium_action_test.c -o $(BUILD)/stadium-action-sanitize
	$(BUILD)/stadium-action-sanitize
	$(CC) $(CFLAGS) $(SANITIZE) -Isrc -Itests src/stadium_bridge.c src/auth.c src/provision.c src/summerlink.c tests/crypto_openssl.c tests/stadium_bridge_test.c $(CRYPTO_LIBS) -o $(BUILD)/stadium-bridge-sanitize
	$(BUILD)/stadium-bridge-sanitize
	$(CC) $(CFLAGS) $(SANITIZE) -DSL_PHASE_RACE_TEST -Isrc -Itests -Iadapters/pokemon-stadium adapters/pokemon-stadium/emulator_link.c src/stadium_bridge.c src/remote.c src/relay.c src/crypto_gcm_openssl.c src/summerlink.c src/session.c src/auth.c src/provision.c tests/crypto_openssl.c tests/stadium_phase_link_test.c $(CRYPTO_LIBS) -o $(BUILD)/stadium-phase-link-sanitize
	$(BUILD)/stadium-phase-link-sanitize
	$(CC) $(CFLAGS) $(SANITIZE) -Isrc src/provision.c tests/provision_test.c -o $(BUILD)/provision-sanitize
	$(BUILD)/provision-sanitize
	$(CC) $(CFLAGS) $(SANITIZE) -Isrc src/summerlink.c src/provision.c src/lan.c src/auth.c tests/crypto_openssl.c tests/auth_test.c $(CRYPTO_LIBS) -o $(BUILD)/auth-sanitize
	$(BUILD)/auth-sanitize
	$(CC) $(CFLAGS) $(SANITIZE) -Isrc src/summerlink.c src/session.c src/game.c src/lan.c tests/progress_test.c -o $(BUILD)/progress-sanitize
	$(BUILD)/progress-sanitize
	$(CC) $(CFLAGS) $(SANITIZE) -Isrc src/relay.c src/provision.c tests/crypto_openssl.c tests/relay_test.c $(CRYPTO_LIBS) -o $(BUILD)/relay-sanitize
	$(BUILD)/relay-sanitize
	$(CC) $(CFLAGS) $(SANITIZE) -Isrc src/usb_gate.c tests/usb_gate_test.c -o $(BUILD)/usb-gate-sanitize
	$(BUILD)/usb-gate-sanitize
	$(CC) $(CFLAGS) $(SANITIZE) -Isrc src/summerlink.c src/provision.c src/auth.c src/remote.c src/crypto_gcm_openssl.c tests/crypto_openssl.c tests/remote_test.c $(CRYPTO_LIBS) -o $(BUILD)/remote-sanitize
	$(BUILD)/remote-sanitize
	$(CC) $(CFLAGS) $(SANITIZE) -Isrc -Itests src/summerlink.c src/provision.c src/auth.c src/remote.c src/stadium_bridge.c src/crypto_gcm_openssl.c tests/crypto_openssl.c tests/stadium_remote_test.c $(CRYPTO_LIBS) -o $(BUILD)/stadium-remote-sanitize
	$(BUILD)/stadium-remote-sanitize
test-crypto:
	@test -n "$(MBEDTLS_INCLUDE)" && test -n "$(MBEDTLS_LIB)" || { echo "Set MBEDTLS_INCLUDE and MBEDTLS_LIB to official Mbed TLS headers and libmbedcrypto"; exit 1; }
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -DSL_TEST_MBEDTLS -Isrc -I$(MBEDTLS_INCLUDE) src/summerlink.c src/provision.c src/lan.c src/auth.c src/crypto_mbedtls.c tests/crypto_openssl.c tests/auth_test.c $(MBEDTLS_LIB) $(CRYPTO_LIBS) -o $(BUILD)/auth-interop
	$(BUILD)/auth-interop
	$(CC) $(CFLAGS) -DSL_TEST_MBEDTLS -Isrc -Itests -I$(MBEDTLS_INCLUDE) src/stadium_bridge.c src/auth.c src/provision.c src/summerlink.c src/crypto_mbedtls.c tests/crypto_openssl.c tests/stadium_bridge_test.c $(MBEDTLS_LIB) $(CRYPTO_LIBS) -o $(BUILD)/stadium-bridge-interop
	$(BUILD)/stadium-bridge-interop
	$(CC) $(CFLAGS) -DSL_RELAY_MBEDTLS -Isrc -I$(MBEDTLS_INCLUDE) src/relay.c src/provision.c src/crypto_mbedtls.c tests/relay_test.c $(MBEDTLS_LIB) -o $(BUILD)/relay-interop
	$(BUILD)/relay-interop
	$(CC) $(CFLAGS) -DSL_REMOTE_MBEDTLS -Isrc -I$(MBEDTLS_INCLUDE) src/summerlink.c src/provision.c src/auth.c src/remote.c src/crypto_gcm_openssl.c src/crypto_gcm_mbedtls.c src/crypto_mbedtls.c tests/crypto_openssl.c tests/remote_test.c $(MBEDTLS_LIB) $(CRYPTO_LIBS) -o $(BUILD)/remote-interop
	$(BUILD)/remote-interop
	$(CC) $(CFLAGS) -DSL_TEST_MBEDTLS -Isrc -Itests -I$(MBEDTLS_INCLUDE) src/summerlink.c src/provision.c src/auth.c src/remote.c src/stadium_bridge.c src/crypto_gcm_openssl.c src/crypto_gcm_mbedtls.c src/crypto_mbedtls.c tests/crypto_openssl.c tests/stadium_remote_test.c $(MBEDTLS_LIB) $(CRYPTO_LIBS) -o $(BUILD)/stadium-remote-interop
	$(BUILD)/stadium-remote-interop
clean:
	rm -f $(BUILD)/test $(BUILD)/sanitize $(BUILD)/session-test $(BUILD)/session-sanitize $(BUILD)/host-test $(BUILD)/host-sanitize $(BUILD)/game-test $(BUILD)/game-sanitize $(BUILD)/lan-test $(BUILD)/lan-sanitize $(BUILD)/cart-test $(BUILD)/cart-sanitize $(BUILD)/pacing-test $(BUILD)/pacing-sanitize $(BUILD)/provision-test $(BUILD)/provision-sanitize $(BUILD)/auth-test $(BUILD)/auth-sanitize $(BUILD)/auth-interop $(BUILD)/progress-test $(BUILD)/progress-sanitize $(BUILD)/relay-test $(BUILD)/relay-sanitize $(BUILD)/relay-interop $(BUILD)/usb-gate-test $(BUILD)/usb-gate-sanitize $(BUILD)/remote-test $(BUILD)/remote-sanitize $(BUILD)/remote-interop $(BUILD)/stadium-action-test $(BUILD)/stadium-action-sanitize $(BUILD)/stadium-action-link-test $(BUILD)/stadium-phase-link-test $(BUILD)/stadium-phase-link-sanitize $(BUILD)/stadium-terminal-test $(BUILD)/stadium-bridge-test $(BUILD)/stadium-bridge-sanitize $(BUILD)/stadium-bridge-interop $(BUILD)/stadium-remote-test $(BUILD)/stadium-remote-sanitize $(BUILD)/stadium-remote-interop
