idf_component_register(
    SRCS "main.c" "camera.c" "ui.c"
    INCLUDE_DIRS "."
    REQUIRES p4eye_board motion_core edge_alert esp_driver_jpeg esp_driver_i2c esp_timer fatfs
             esp_video esp_cam_sensor
)
