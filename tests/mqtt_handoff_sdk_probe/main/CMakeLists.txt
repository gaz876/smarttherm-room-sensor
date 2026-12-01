idf_component_register(SRCS "probe.c" "room_mqtt_handoff.c" "room_mqtt_handoff_idf.c"
    INCLUDE_DIRS "." REQUIRES esp_timer freertos)
