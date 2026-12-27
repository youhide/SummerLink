idf_component_register(
    SRCS "main.c" "wifi_lan.c" "local_setup.c" "../../../src/summerlink.c" "../../../src/session.c"
         "../../../src/host.c" "../../../src/usb_gate.c" "../../../src/lan.c" "../../../src/provision.c"
         "../../../src/auth.c" "../../../src/relay.c" "../../../src/crypto_mbedtls.c"
    INCLUDE_DIRS "../../../src"
    REQUIRES usb esp_timer esp_driver_uart esp_wifi esp_event esp_netif nvs_flash lwip mbedtls
)
