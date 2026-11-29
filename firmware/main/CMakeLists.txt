set(WEB_PAGE "${CMAKE_CURRENT_LIST_DIR}/../../web/index.html")

# The console page is embedded gzipped and served with Content-Encoding: gzip,
# which keeps ~76 KB of flash free (the ESP32-C3 board has 4 MB total).
set(WEB_PAGE_GZ "${CMAKE_CURRENT_BINARY_DIR}/index.html.gz")
# The component file is also parsed in script mode for the dependency scan, where
# custom commands are not scriptable.
if(NOT CMAKE_BUILD_EARLY_EXPANSION)
    idf_build_get_property(python PYTHON)
    add_custom_command(
        OUTPUT "${WEB_PAGE_GZ}"
        COMMAND "${python}" "${CMAKE_CURRENT_LIST_DIR}/../../tools/gzip_web.py"
                "${WEB_PAGE}" "${WEB_PAGE_GZ}"
        DEPENDS "${WEB_PAGE}" "${CMAKE_CURRENT_LIST_DIR}/../../tools/gzip_web.py"
        COMMENT "Compressing web console page"
        VERBATIM)
endif()

idf_component_register(
    SRCS
        "main.c" "modem.c" "power_policy.c" "telemetry.c" "ble_lifecycle_policy.c" "factory_reset.c" "console.c" "pdu.c" "sms.c" "sms_assembly.c" "sms_seen.c" "sms_spool.c" "sms_spool_core.c" "sms_text.c" "phone_region.c" "phone_origin.c" "peer_mark.c" "peer_mark_core.c"
        "pbbp2.c" "cmd.c" "map_store.c" "feishu.c" "feishu_proto.c" "cfg.c" "wifi.c"
        "ble.c" "health.c" "net_health.c" "storage.c" "lan_web.c" "rpc.c" "firmware_update.c" "board.c"
        "wap_mms.c" "mms_policy.c" "mms_fetch.c" "mms_inbox.c"
    INCLUDE_DIRS "."
    PRIV_REQUIRES
        esp_http_server esp_http_client espressif__esp_websocket_client
        esp_wifi esp_event esp_netif esp_timer esp_partition spi_flash esp_pm esp_hw_support
        esp_driver_gpio esp_driver_uart esp_driver_usb_serial_jtag
        bt nvs_flash fatfs wear_levelling joltwallet__littlefs json mbedtls app_update bootloader_support esp_app_format lwip esp_driver_tsens)

target_add_binary_data(${COMPONENT_LIB} "${WEB_PAGE_GZ}" BINARY RENAME_TO "index_html_gz")
target_link_libraries(${COMPONENT_LIB} INTERFACE "-u smsf_board_descriptor")
