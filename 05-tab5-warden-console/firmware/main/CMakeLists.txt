idf_component_register(
    SRCS "main.c"
    INCLUDE_DIRS "."
    REQUIRES alert_store edge_alert esp_timer lwip m5stack_tab5
)
