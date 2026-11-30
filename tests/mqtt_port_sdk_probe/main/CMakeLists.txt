idf_component_register(SRCS "probe.c" "room_mqtt_policy.c" "room_mqtt_store_binding.c" "room_mqtt_owner.c" "room_mqtt_sample.c" "room_measure.c" "sht40.c"
                       INCLUDE_DIRS "."
                       REQUIRES mosquitto esp_netif esp_event esp_timer heap lwip)

# Fault injection is linked only into the isolated QEMU fixture.
foreach(symbol keepalive__init db__open retain__init mux__init mosquitto__calloc mosquitto__realloc)
    target_link_options(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=${symbol}")
endforeach()
