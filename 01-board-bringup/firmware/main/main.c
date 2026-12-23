/*
 * ESP32-P4X-EYE board bring-up.
 *
 * Runs one check per board part, shows progress on the LCD and prints a
 * machine-readable report on the serial console (see report.h). Interactive
 * checks (buttons, knob) ask you to do something on the LCD and time out.
 */
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include "board_pins.h"
#include "driver/i2c_master.h"
#include "esp_chip_info.h"
#include "esp_flash.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_psram.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lcd.h"
#include "periph.h"
#include "report.h"

static const char *TAG = "bringup";
static report_t s_report;
static bool s_have_lcd;

#define BUTTON_WINDOW_MS   10000
#define KNOB_WINDOW_MS     8000
#define SD_TEST_BYTES      (1024 * 1024)

/* QMA6100P accelerometer: 7-bit address 0x12 (AD0 low) or 0x13, chip-id register 0x00 */
#define QMA6100P_ADDR_A    0x12
#define QMA6100P_ADDR_B    0x13
#define QMA6100P_REG_CHIP  0x00

/* ---------------------------------------------------------------- UI helpers */

static void screen(const char *title, const char *body, uint16_t accent)
{
    if (!s_have_lcd) {
        return;
    }
    gfx_fb_t *fb = lcd_fb();
    gfx_fill(fb, GFX_DARK);
    gfx_rect(fb, 0, 0, fb->width, 34, accent);
    gfx_text(fb, 8, 10, title, GFX_BLACK, 2);
    gfx_text(fb, 8, 48, body, GFX_WHITE, 2);
    lcd_flush();
}

static void show_report(void)
{
    if (!s_have_lcd) {
        return;
    }
    gfx_fb_t *fb = lcd_fb();
    gfx_fill(fb, GFX_DARK);
    char line[48];
    int fails = report_count(&s_report, RESULT_FAIL);
    gfx_rect(fb, 0, 0, fb->width, 26, fails ? GFX_RED : GFX_GREEN);
    snprintf(line, sizeof(line), "%s  %d fail", fails ? "CHECK" : "ALL OK", fails);
    gfx_text(fb, 6, 6, line, GFX_BLACK, 2);
    int y = 32;
    for (int i = 0; i < s_report.count && y < fb->height - 9; i++) {
        const report_item_t *it = &s_report.items[i];
        uint16_t c = it->status == RESULT_PASS ? GFX_GREEN :
                     it->status == RESULT_FAIL ? GFX_RED :
                     it->status == RESULT_SKIP ? GFX_GREY : GFX_CYAN;
        snprintf(line, sizeof(line), "%-4s %-10.10s %.18s", report_status_str(it->status), it->name, it->value);
        gfx_text(fb, 4, y, line, c, 1);
        y += 11;
    }
    lcd_flush();
}

/* ---------------------------------------------------------------- checks */

static void check_chip(void)
{
    esp_chip_info_t info;
    esp_chip_info(&info);
    uint32_t flash = 0;
    esp_flash_get_size(NULL, &flash);
    char v[REPORT_VALUE_LEN];
    snprintf(v, sizeof(v), "rev v%d.%d", info.revision / 100, info.revision % 100);
    report_add(&s_report, "chip", RESULT_INFO, v, "%d cores; flash %" PRIu32 " MiB", info.cores, flash >> 20);

    size_t psram = esp_psram_get_size();
    snprintf(v, sizeof(v), "%u MiB", (unsigned)(psram >> 20));
    report_add(&s_report, "psram", psram >= (8u << 20) ? RESULT_PASS : RESULT_FAIL, v,
               "free %u KiB", (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) >> 10));
}

static void check_lcd(esp_err_t init_err)
{
    if (init_err != ESP_OK) {
        report_add(&s_report, "lcd", RESULT_FAIL, esp_err_to_name(init_err), "panel init failed");
        return;
    }
    /* Colour bars: look for red, green, blue, white, black in that order */
    gfx_fb_t *fb = lcd_fb();
    const uint16_t bars[] = { GFX_RED, GFX_GREEN, GFX_BLUE, GFX_WHITE, GFX_BLACK };
    int w = fb->width / 5;
    for (int i = 0; i < 5; i++) {
        gfx_rect(fb, i * w, 0, (i == 4) ? fb->width - 4 * w : w, fb->height, bars[i]);
    }
    gfx_text(fb, 10, 110, "R G B W K", GFX_YELLOW, 3);
    int64_t t0 = esp_timer_get_time();
    lcd_flush();
    int64_t us = esp_timer_get_time() - t0;
    char v[REPORT_VALUE_LEN];
    snprintf(v, sizeof(v), "%.1f fps", 1e6 / (double)us);
    report_add(&s_report, "lcd", RESULT_INFO, v, "check colour bars R G B W K");
    vTaskDelay(pdMS_TO_TICKS(1500));
}

static void check_backlight(void)
{
    for (int p = 100; p >= 0; p -= 10) {
        lcd_backlight(p);
        vTaskDelay(pdMS_TO_TICKS(60));
    }
    for (int p = 0; p <= 100; p += 10) {
        lcd_backlight(p);
        vTaskDelay(pdMS_TO_TICKS(60));
    }
    report_add(&s_report, "backlight", RESULT_INFO, "faded", "screen should dim and come back");
}

static void check_fill_light(void)
{
    if (fill_light_init() != ESP_OK) {
        report_add(&s_report, "fill_light", RESULT_FAIL, "ledc", "PWM setup failed");
        return;
    }
    screen("FILL LIGHT", "Watch the\nwhite LED:\nfade up and\ndown twice", GFX_YELLOW);
    for (int rep = 0; rep < 2; rep++) {
        for (int p = 0; p <= 100; p += 5) {
            fill_light_set(p);
            vTaskDelay(pdMS_TO_TICKS(25));
        }
        for (int p = 100; p >= 0; p -= 5) {
            fill_light_set(p);
            vTaskDelay(pdMS_TO_TICKS(25));
        }
    }
    fill_light_set(0);
    report_add(&s_report, "fill_light", RESULT_INFO, "faded x2", "GPIO%d PWM 20 kHz", P4EYE_FILL_LIGHT);
}

static void check_mic(void)
{
    if (mic_init(16000) != ESP_OK) {
        report_add(&s_report, "mic", RESULT_FAIL, "i2s", "PDM RX init failed");
        return;
    }
    screen("MICROPHONE", "Listening\nfor 1 s...\nclap or talk", GFX_CYAN);
    static int16_t buf[1024];
    mic_read(buf, 1024, 200);   /* drop start-up samples */
    double sum = 0, sum2 = 0;
    size_t total = 0;
    int clipped = 0;
    int16_t lo = INT16_MAX, hi = INT16_MIN;
    int64_t until = esp_timer_get_time() + 1000000;
    while (esp_timer_get_time() < until) {
        size_t n = mic_read(buf, 1024, 100);
        for (size_t i = 0; i < n; i++) {
            sum += buf[i];
            sum2 += (double)buf[i] * buf[i];
            lo = buf[i] < lo ? buf[i] : lo;
            hi = buf[i] > hi ? buf[i] : hi;
            clipped += (buf[i] == INT16_MAX || buf[i] == INT16_MIN);
        }
        total += n;
    }
    if (total < 8000) {
        report_add(&s_report, "mic", RESULT_FAIL, "no data", "got %u samples in 1 s", (unsigned)total);
        return;
    }
    double mean = sum / total;
    double rms = sqrt(sum2 / total - mean * mean);
    double dbfs = 20.0 * log10((rms + 1e-9) / 32768.0);
    char v[REPORT_VALUE_LEN];
    snprintf(v, sizeof(v), "%.1f dBFS", dbfs);
    bool alive = (hi - lo) > 8 && rms > 1.0;
    report_add(&s_report, "mic", alive ? RESULT_PASS : RESULT_FAIL, v, "%u samples; range %d..%d; clipped %d",
               (unsigned)total, lo, hi, clipped);
}

static void check_sd(void)
{
    screen("MICRO SD", "Mounting and\nwriting 1 MiB", GFX_BLUE);
    esp_err_t err = sdcard_mount();
    if (err != ESP_OK) {
        report_add(&s_report, "sd_mount", RESULT_FAIL, esp_err_to_name(err), "insert a FAT32 card and rerun");
        return;
    }
    char v[REPORT_VALUE_LEN];
    snprintf(v, sizeof(v), "%" PRIu32 " MiB", sdcard_capacity_mib());
    report_add(&s_report, "sd_mount", RESULT_PASS, v, "mounted at %s", SDCARD_MOUNT_POINT);

    const char *path = SDCARD_MOUNT_POINT "/bringup.bin";
    uint8_t *block = heap_caps_malloc(32 * 1024, MALLOC_CAP_DMA);
    if (!block) {
        report_add(&s_report, "sd_rw", RESULT_FAIL, "no mem", "buffer alloc failed");
        return;
    }
    FILE *f = fopen(path, "wb");
    if (!f) {
        report_add(&s_report, "sd_rw", RESULT_FAIL, "open", "cannot create %s", path);
        free(block);
        return;
    }
    int64_t t0 = esp_timer_get_time();
    for (int off = 0; off < SD_TEST_BYTES; off += 32 * 1024) {
        for (int i = 0; i < 32 * 1024; i++) {
            block[i] = (uint8_t)((off + i) * 31 + 7);
        }
        fwrite(block, 1, 32 * 1024, f);
    }
    fclose(f);
    double write_s = (esp_timer_get_time() - t0) / 1e6;

    f = fopen(path, "rb");
    int bad = 0;
    t0 = esp_timer_get_time();
    for (int off = 0; f && off < SD_TEST_BYTES; off += 32 * 1024) {
        size_t n = fread(block, 1, 32 * 1024, f);
        for (size_t i = 0; i < n; i++) {
            bad += block[i] != (uint8_t)((off + (int)i) * 31 + 7);
        }
        bad += (int)(32 * 1024 - n);
    }
    double read_s = (esp_timer_get_time() - t0) / 1e6;
    if (f) {
        fclose(f);
    }
    remove(path);
    free(block);
    snprintf(v, sizeof(v), "W %.1f R %.1f MB/s", 1.048576 / write_s, 1.048576 / read_s);
    report_add(&s_report, "sd_rw", bad == 0 ? RESULT_PASS : RESULT_FAIL, v, "%d bad bytes in 1 MiB", bad);
}

static void check_battery(void)
{
    if (battery_init() != ESP_OK) {
        report_add(&s_report, "battery", RESULT_FAIL, "adc", "ADC or calibration init failed");
        return;
    }
    int mv = battery_mv();
    char v[REPORT_VALUE_LEN];
    snprintf(v, sizeof(v), "%d mV", mv);
    if (mv < 0) {
        report_add(&s_report, "battery", RESULT_FAIL, v, "read error");
    } else {
        report_add(&s_report, "battery", RESULT_INFO, v, "%s", mv < 3000 ? "no battery or USB only" : "battery present");
    }
}

static void check_i2c(void)
{
    i2c_master_bus_handle_t bus = NULL;
    const i2c_master_bus_config_t cfg = {
        .i2c_port = P4EYE_I2C_PORT,
        .sda_io_num = P4EYE_I2C_SDA,
        .scl_io_num = P4EYE_I2C_SCL,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    if (i2c_new_master_bus(&cfg, &bus) != ESP_OK) {
        report_add(&s_report, "i2c_bus", RESULT_FAIL, "init", "bus init failed");
        return;
    }
    char found[REPORT_DETAIL_LEN] = "";
    int n = 0;
    uint8_t accel_addr = 0;
    for (uint8_t a = 0x08; a < 0x78; a++) {
        if (i2c_master_probe(bus, a, 20) == ESP_OK) {
            n++;
            size_t l = strlen(found);
            snprintf(found + l, sizeof(found) - l, "%s0x%02X", l ? " " : "", a);
            if (a == QMA6100P_ADDR_A || a == QMA6100P_ADDR_B) {
                accel_addr = a;
            }
        }
    }
    char v[REPORT_VALUE_LEN];
    snprintf(v, sizeof(v), "%d device(s)", n);
    report_add(&s_report, "i2c_bus", n > 0 ? RESULT_PASS : RESULT_FAIL, v, "%s", n ? found : "nothing answered");

    if (!accel_addr) {
        report_add(&s_report, "accel", RESULT_FAIL, "not found", "no answer at 0x12/0x13");
    } else {
        i2c_master_dev_handle_t dev = NULL;
        const i2c_device_config_t dcfg = {
            .dev_addr_length = I2C_ADDR_BIT_LEN_7,
            .device_address = accel_addr,
            .scl_speed_hz = 100000,
        };
        uint8_t reg = QMA6100P_REG_CHIP, id = 0;
        esp_err_t err = i2c_master_bus_add_device(bus, &dcfg, &dev);
        if (err == ESP_OK) {
            err = i2c_master_transmit_receive(dev, &reg, 1, &id, 1, 50);
            i2c_master_bus_rm_device(dev);
        }
        snprintf(v, sizeof(v), "id 0x%02X @0x%02X", id, accel_addr);
        report_add(&s_report, "accel", err == ESP_OK ? RESULT_PASS : RESULT_FAIL, v,
                   "QMA6100P datasheet chip id is 0x90");
    }
    i2c_del_master_bus(bus);
}

static void check_buttons(void)
{
    if (buttons_init() != ESP_OK) {
        report_add(&s_report, "buttons", RESULT_FAIL, "gpio", "init failed");
        return;
    }
    uint32_t seen = 0;
    int64_t until = esp_timer_get_time() + (int64_t)BUTTON_WINDOW_MS * 1000;
    while (esp_timer_get_time() < until && seen != (1u << BUTTONS_COUNT) - 1) {
        seen |= buttons_state();
        char body[96];
        snprintf(body, sizeof(body), "Press each:\n%s %s\n%s %s\n%d s left",
                 (seen & 1) ? "--" : button_name(0), (seen & 2) ? "--" : button_name(1),
                 (seen & 4) ? "--" : button_name(2), (seen & 8) ? "--" : button_name(3),
                 (int)((until - esp_timer_get_time()) / 1000000));
        screen("BUTTONS", body, GFX_ORANGE);
        vTaskDelay(pdMS_TO_TICKS(50));
    }
    char missing[REPORT_DETAIL_LEN] = "";
    for (int i = 0; i < BUTTONS_COUNT; i++) {
        if (!(seen & (1u << i))) {
            size_t l = strlen(missing);
            snprintf(missing + l, sizeof(missing) - l, "%s%s", l ? " " : "", button_name(i));
        }
    }
    char v[REPORT_VALUE_LEN];
    snprintf(v, sizeof(v), "%d/%d seen", __builtin_popcount(seen), BUTTONS_COUNT);
    report_add(&s_report, "buttons", missing[0] ? RESULT_FAIL : RESULT_PASS, v,
               missing[0] ? "not pressed: %s" : "all pressed%s", missing);
}

static void check_knob(void)
{
    if (encoder_init() != ESP_OK) {
        report_add(&s_report, "knob", RESULT_FAIL, "pcnt", "init failed");
        return;
    }
    int start = encoder_count(), lo = 0, hi = 0;
    bool pressed = false;
    int64_t until = esp_timer_get_time() + (int64_t)KNOB_WINDOW_MS * 1000;
    while (esp_timer_get_time() < until) {
        int d = encoder_count() - start;
        lo = d < lo ? d : lo;
        hi = d > hi ? d : hi;
        pressed |= encoder_pressed();
        if (hi >= 3 && lo <= -3 && pressed) {
            break;
        }
        char body[96];
        snprintf(body, sizeof(body), "Turn left,\nturn right,\nthen press\n\npos %+d  %s", d, pressed ? "PRESS ok" : "");
        screen("KNOB", body, GFX_ORANGE);
        vTaskDelay(pdMS_TO_TICKS(50));
    }
    char v[REPORT_VALUE_LEN];
    snprintf(v, sizeof(v), "%+d..%+d", lo, hi);
    report_add(&s_report, "knob_turn", (hi >= 3 && lo <= -3) ? RESULT_PASS : RESULT_FAIL, v,
               "need 3 detents each way");
    report_add(&s_report, "knob_press", pressed ? RESULT_PASS : RESULT_FAIL, pressed ? "seen" : "not seen",
               "GPIO%d active low", P4EYE_ENC_PRESS);
}

/* ---------------------------------------------------------------- main */

void app_main(void)
{
    report_init(&s_report);
    ESP_LOGI(TAG, "ESP32-P4X-EYE bring-up starting");

    check_chip();

    esp_err_t lcd_err = lcd_init();
    s_have_lcd = (lcd_err == ESP_OK);
    if (s_have_lcd) {
        lcd_backlight(100);
    }
    check_lcd(lcd_err);
    if (s_have_lcd) {
        check_backlight();
    }
    check_fill_light();
    check_mic();
    check_sd();
    check_battery();
    check_i2c();
    check_buttons();
    check_knob();
    report_add(&s_report, "camera", RESULT_SKIP, "-", "covered by p4x-eye-camera-trap");
    report_add(&s_report, "wifi_c6", RESULT_SKIP, "-", "needs esp_hosted; see camera trap");

    char line[160];
    printf("\n");
    for (int i = 0; i < s_report.count; i++) {
        report_format_line(&s_report, i, line, sizeof(line));
        printf("%s\n", line);
    }
    report_format_summary(&s_report, line, sizeof(line));
    printf("%s\n", line);
    show_report();
    ESP_LOGI(TAG, "done; press RESET to run again");
}
