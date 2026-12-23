#include "camera.h"
#include <fcntl.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>
#include "board_pins.h"
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "esp_cam_sensor_xclk.h"
#include "esp_check.h"
#include "esp_log.h"
#include "esp_video_device.h"
#include "esp_video_init.h"
#include "linux/videodev2.h"

static const char *TAG = "camera";

#define N_BUFFERS 3

static int s_fd = -1;
static uint8_t *s_buf[N_BUFFERS];
static uint32_t s_w, s_h;

esp_err_t camera_start(uint32_t width, uint32_t height)
{
    /* The camera rail is enabled together with the LCD (lcd_init); here: I2C, XCLK, reset */
    i2c_master_bus_handle_t i2c = NULL;
    if (i2c_master_get_bus_handle(P4EYE_I2C_PORT, &i2c) != ESP_OK) {
        const i2c_master_bus_config_t bus = {
            .i2c_port = P4EYE_I2C_PORT,
            .sda_io_num = P4EYE_I2C_SDA,
            .scl_io_num = P4EYE_I2C_SCL,
            .clk_source = I2C_CLK_SRC_DEFAULT,
            .glitch_ignore_cnt = 7,
            .flags.enable_internal_pullup = true,
        };
        ESP_RETURN_ON_ERROR(i2c_new_master_bus(&bus, &i2c), TAG, "i2c");
    }

    esp_cam_sensor_xclk_handle_t xclk = NULL;
    const esp_cam_sensor_xclk_config_t xclk_cfg = {
        .esp_clock_router_cfg = { .xclk_pin = P4EYE_CAM_XCLK, .xclk_freq_hz = P4EYE_CAM_XCLK_HZ },
    };
    ESP_RETURN_ON_ERROR(esp_cam_sensor_xclk_allocate(ESP_CAM_SENSOR_XCLK_ESP_CLOCK_ROUTER, &xclk), TAG, "xclk");
    ESP_RETURN_ON_ERROR(esp_cam_sensor_xclk_start(xclk, &xclk_cfg), TAG, "xclk start");

    const esp_video_init_csi_config_t csi = {
        .sccb_config = { .init_sccb = false, .i2c_handle = i2c, .freq = 400000 },
        .reset_pin = P4EYE_CAM_RST,
        .pwdn_pin = -1,
    };
    const esp_video_init_config_t vcfg = { .csi = &csi };
    ESP_RETURN_ON_ERROR(esp_video_init(&vcfg), TAG, "esp_video_init");

    s_fd = open(ESP_VIDEO_MIPI_CSI_DEVICE_NAME, O_RDONLY);
    ESP_RETURN_ON_FALSE(s_fd >= 0, ESP_FAIL, TAG, "open %s", ESP_VIDEO_MIPI_CSI_DEVICE_NAME);

    struct v4l2_format fmt = {
        .type = V4L2_BUF_TYPE_VIDEO_CAPTURE,
        .fmt.pix = { .width = width, .height = height, .pixelformat = V4L2_PIX_FMT_RGB565 },
    };
    ESP_RETURN_ON_FALSE(ioctl(s_fd, VIDIOC_S_FMT, &fmt) == 0, ESP_FAIL, TAG, "S_FMT");
    ESP_RETURN_ON_FALSE(ioctl(s_fd, VIDIOC_G_FMT, &fmt) == 0, ESP_FAIL, TAG, "G_FMT");
    s_w = fmt.fmt.pix.width;
    s_h = fmt.fmt.pix.height;

    struct v4l2_requestbuffers req = { .count = N_BUFFERS, .type = V4L2_BUF_TYPE_VIDEO_CAPTURE,
                                       .memory = V4L2_MEMORY_MMAP };
    ESP_RETURN_ON_FALSE(ioctl(s_fd, VIDIOC_REQBUFS, &req) == 0, ESP_FAIL, TAG, "REQBUFS");
    for (int i = 0; i < N_BUFFERS; i++) {
        struct v4l2_buffer b = { .type = V4L2_BUF_TYPE_VIDEO_CAPTURE, .memory = V4L2_MEMORY_MMAP, .index = i };
        ESP_RETURN_ON_FALSE(ioctl(s_fd, VIDIOC_QUERYBUF, &b) == 0, ESP_FAIL, TAG, "QUERYBUF");
        s_buf[i] = mmap(NULL, b.length, PROT_READ | PROT_WRITE, MAP_SHARED, s_fd, b.m.offset);
        ESP_RETURN_ON_FALSE(s_buf[i] != MAP_FAILED, ESP_FAIL, TAG, "mmap");
        ESP_RETURN_ON_FALSE(ioctl(s_fd, VIDIOC_QBUF, &b) == 0, ESP_FAIL, TAG, "QBUF");
    }
    int type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    ESP_RETURN_ON_FALSE(ioctl(s_fd, VIDIOC_STREAMON, &type) == 0, ESP_FAIL, TAG, "STREAMON");
    ESP_LOGI(TAG, "streaming %lux%lu RGB565", (unsigned long)s_w, (unsigned long)s_h);
    return ESP_OK;
}

esp_err_t camera_grab(camera_frame_t *f)
{
    struct v4l2_buffer b = { .type = V4L2_BUF_TYPE_VIDEO_CAPTURE, .memory = V4L2_MEMORY_MMAP };
    ESP_RETURN_ON_FALSE(ioctl(s_fd, VIDIOC_DQBUF, &b) == 0, ESP_FAIL, TAG, "DQBUF");
    f->rgb565 = (uint16_t *)s_buf[b.index];
    f->width = s_w;
    f->height = s_h;
    f->bytes = b.bytesused;
    f->index = (int)b.index;
    return ESP_OK;
}

void camera_release(const camera_frame_t *f)
{
    struct v4l2_buffer b = { .type = V4L2_BUF_TYPE_VIDEO_CAPTURE, .memory = V4L2_MEMORY_MMAP,
                             .index = (uint32_t)f->index };
    ioctl(s_fd, VIDIOC_QBUF, &b);
}
