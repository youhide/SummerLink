idf_component_register(
    SRCS "main.c" "../../../src/summerlink.c" "../../../src/session.c" "../../../src/host.c"
    INCLUDE_DIRS "../../../src"
    REQUIRES usb esp_timer
)
