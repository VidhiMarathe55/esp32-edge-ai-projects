# Board layer for the ESP32-P4X-EYE using only drivers that ship with ESP-IDF.
idf_component_register(
    SRCS "gfx.c" "lcd.c" "periph.c"
    INCLUDE_DIRS "."
    REQUIRES esp_driver_gpio esp_driver_ledc esp_driver_spi esp_driver_i2s esp_driver_pcnt
             esp_driver_sdmmc esp_lcd esp_adc fatfs sdmmc
)
