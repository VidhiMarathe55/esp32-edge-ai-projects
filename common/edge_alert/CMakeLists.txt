# Edge alert: portable JSON formatter + Wi-Fi/UDP sender for ESP-IDF.
idf_component_register(
    SRCS "edge_alert_fmt.c" "edge_alert_net.c"
    INCLUDE_DIRS "."
    REQUIRES esp_wifi esp_netif esp_event nvs_flash lwip
)
