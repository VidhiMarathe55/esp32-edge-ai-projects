idf_component_register(
    SRCS "main.c" "ui.c"
    INCLUDE_DIRS "."
    REQUIRES p4eye_board sentinel_dsp edge_alert esp_timer
)
