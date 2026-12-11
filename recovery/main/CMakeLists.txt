idf_component_register(
    SRCS "update_fetch.c" "update_contract.c" "update_portal.c" "update_mode.c" "recovery_main.c" "ui_min.c" "wifi_install.c" "install_layout.c" "install_stream.c" "install_engine.c" "installer_screen.c" "installer_codes.c" "../../shared/installer_handoff.c"
    INCLUDE_DIRS "." "../../shared"
    EMBED_TXTFILES "update_wifi.html"
    REQUIRES esp_http_server json display_min installer_qr bt mbedtls nvs_flash spi_flash esp_wifi esp_coex esp_netif esp_http_client bootloader_support
)
