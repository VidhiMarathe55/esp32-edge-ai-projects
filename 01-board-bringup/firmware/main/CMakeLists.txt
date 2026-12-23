idf_component_register(
    SRCS "main.c" "report.c"
    INCLUDE_DIRS "."
    REQUIRES p4eye_board esp_driver_i2c esp_psram esp_timer spi_flash
)
