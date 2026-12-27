idf_component_register(
    SRCS "main.c" "wifi_lan.c" "../../../src/summerlink.c" "../../../src/session.c"
         "../../../src/host.c" "../../../src/lan.c"
    INCLUDE_DIRS "../../../src"
    REQUIRES usb esp_timer esp_wifi esp_event esp_netif nvs_flash lwip
)
