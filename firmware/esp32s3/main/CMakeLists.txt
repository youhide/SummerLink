set(encrypted_sources)
if(CONFIG_SUMMERLINK_ENABLE_ENCRYPTED_RELAY)
    list(APPEND encrypted_sources "../../../src/remote.c" "../../../src/crypto_gcm_mbedtls.c")
endif()
set(semantic_sources)
if(CONFIG_SUMMERLINK_ENABLE_STADIUM_SEMANTIC OR CONFIG_SUMMERLINK_ENABLE_STADIUM_RELAY)
    list(APPEND semantic_sources "../../../src/stadium_bridge.c")
endif()
set(wifi_source "wifi_lan.c")
set(party_sources)
if(CONFIG_SUMMERLINK_ENABLE_PARTY)
    set(wifi_source "wifi_lan_party.c")
    list(APPEND party_sources "../../../src/party_game.c" "../../../src/party_bridge.c" "../../../src/party_secure.c"
         "../../../src/crypto_gcm_mbedtls.c")
endif()
idf_component_register(
    SRCS "main.c" ${wifi_source} "local_setup.c" "../../../src/summerlink.c" "../../../src/session.c"
         "../../../src/host.c" "../../../src/usb_gate.c" "../../../src/lan.c" "../../../src/provision.c"
         "../../../src/auth.c" "../../../src/relay.c" "../../../src/crypto_mbedtls.c" ${encrypted_sources} ${semantic_sources} ${party_sources}
    INCLUDE_DIRS "../../../src"
    REQUIRES usb esp_timer esp_driver_uart esp_wifi esp_event esp_netif nvs_flash lwip mbedtls
)

if(CONFIG_SUMMERLINK_ENABLE_PARTY)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE SL_PARTY_HOST=1)
endif()
