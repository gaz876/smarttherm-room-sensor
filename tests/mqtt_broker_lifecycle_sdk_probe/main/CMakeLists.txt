idf_component_register(SRCS "probe.c" "room_mqtt_exchange.c" "room_peer_binding.c" "room_mqtt_boot_lease.c" "room_mqtt_handoff.c" "room_mqtt_handoff_idf.c" "room_sensor_service.c" "room_mqtt_owner.c" "room_mqtt_sample.c" "room_measure.c" "sht40.c"
                       INCLUDE_DIRS "." REQUIRES mosquitto esp_netif esp_event esp_timer nvs_flash esp_system lwip freertos)
