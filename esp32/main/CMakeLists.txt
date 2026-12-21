idf_component_register(
    SRCS "main.c" "net_bridge.c" "spi_bridge.c"
    INCLUDE_DIRS "." "../../src/mac030"
    REQUIRES driver esp_wifi esp_event esp_netif nvs_flash lwip tailtiny
)
