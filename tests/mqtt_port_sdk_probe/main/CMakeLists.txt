idf_component_register(SRCS "probe.c" "room_mqtt_policy.c"
                       INCLUDE_DIRS "."
                       REQUIRES mosquitto esp_netif esp_event esp_timer heap lwip)
