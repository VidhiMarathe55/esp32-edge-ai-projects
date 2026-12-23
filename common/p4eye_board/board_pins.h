/*
 * ESP32-P4X-EYE pin map, in one place.
 *
 * Taken from Espressif's board support package for the ESP32-P4-EYE
 * (github.com/espressif/esp-bsp, bsp/esp32_p4_eye, Apache-2.0), which the
 * ESP32-P4X-EYE (chip revision v3.x) shares. Check the schematic of your board
 * revision before relying on a pin for anything that can be damaged.
 */
#pragma once

#include "driver/gpio.h"
#include "driver/spi_common.h"
#include "esp_adc/adc_oneshot.h"

/* ---- 1.54" 240x240 ST7789 LCD on SPI2 ---- */
#define P4EYE_LCD_SPI_HOST      SPI2_HOST
#define P4EYE_LCD_SCLK          GPIO_NUM_17
#define P4EYE_LCD_MOSI          GPIO_NUM_16
#define P4EYE_LCD_DC            GPIO_NUM_19
#define P4EYE_LCD_CS            GPIO_NUM_18
#define P4EYE_LCD_RST           GPIO_NUM_15
#define P4EYE_LCD_BACKLIGHT     GPIO_NUM_20
#define P4EYE_LCD_H_RES         240
#define P4EYE_LCD_V_RES         240
#define P4EYE_LCD_PCLK_HZ       (40 * 1000 * 1000)   /* BSP uses 80 MHz; 40 MHz is a safe start */

/* LCD and camera share one power-enable line; it is an RTC GPIO */
#define P4EYE_LCD_CAM_PWR_EN    GPIO_NUM_12

/* ---- Camera (MIPI-CSI, OV2710) control pins ---- */
#define P4EYE_CAM_XCLK          GPIO_NUM_11
#define P4EYE_CAM_RST           GPIO_NUM_26
#define P4EYE_CAM_XCLK_HZ       (24 * 1000 * 1000)

/* ---- Shared I2C bus (camera SCCB, QMA6100P accelerometer) ---- */
#define P4EYE_I2C_PORT          I2C_NUM_0
#define P4EYE_I2C_SCL           GPIO_NUM_13
#define P4EYE_I2C_SDA           GPIO_NUM_14

/* ---- PDM digital microphone ---- */
#define P4EYE_MIC_PDM_CLK       GPIO_NUM_22
#define P4EYE_MIC_PDM_DIN       GPIO_NUM_21

/* ---- Rotary encoder ---- */
#define P4EYE_ENC_A             GPIO_NUM_48
#define P4EYE_ENC_B             GPIO_NUM_47
#define P4EYE_ENC_PRESS         GPIO_NUM_2      /* active low */

/* ---- Buttons (all active low) ---- */
#define P4EYE_BTN_1             GPIO_NUM_35
#define P4EYE_BTN_PREV          GPIO_NUM_4
#define P4EYE_BTN_NEXT          GPIO_NUM_5
#define P4EYE_BTN_ENTER         GPIO_NUM_3

/* ---- Light: the BSP calls this LED_1 (active high); it drives the white fill light ---- */
#define P4EYE_FILL_LIGHT        GPIO_NUM_23

/* ---- microSD on SDMMC slot 0 ---- */
#define P4EYE_SD_CLK            GPIO_NUM_43
#define P4EYE_SD_CMD            GPIO_NUM_44
#define P4EYE_SD_D0             GPIO_NUM_39
#define P4EYE_SD_D1             GPIO_NUM_40
#define P4EYE_SD_D2             GPIO_NUM_41
#define P4EYE_SD_D3             GPIO_NUM_42
#define P4EYE_SD_DET            GPIO_NUM_45
#define P4EYE_SD_PWR_EN         GPIO_NUM_46     /* active low */
#define P4EYE_SD_IO_LDO_CHAN    4               /* on-chip LDO channel feeding the SD I/O */

/* ---- Battery voltage through a 1:2 divider ---- */
#define P4EYE_BAT_ADC_UNIT      ADC_UNIT_2
#define P4EYE_BAT_ADC_CHAN      ADC_CHANNEL_2
#define P4EYE_BAT_DIVIDER       2

/* ---- LEDC allocation used by this code ---- */
#define P4EYE_LEDC_TIMER_BL     LEDC_TIMER_1
#define P4EYE_LEDC_CHAN_BL      LEDC_CHANNEL_0
#define P4EYE_LEDC_TIMER_FILL   LEDC_TIMER_2
#define P4EYE_LEDC_CHAN_FILL    LEDC_CHANNEL_1
