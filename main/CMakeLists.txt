idf_component_register(
    SRCS
        "main.c"
        "wifi_mgr.c"
        "web_server.c"
        "usb_explorer.c"
        "spectrometer_probe.c"
        "system_forensic.c"
        "ring_log.c"
    INCLUDE_DIRS "."
    REQUIRES
        esp_wifi
        esp_http_server
        esp_event
        esp_timer
        esp_netif
        nvs_flash
        mdns
        json
        usb
        spi_flash
        esp_psram
    EMBED_FILES "${PROJECT_DIR}/web/index.html"
)
