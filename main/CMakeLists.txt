set(room_netlab_deps)
# Dependency discovery precedes Kconfig. The pin is staged by the isolated
# target build; a normal checkout never resolves a development dependency.
if(EXISTS "${CMAKE_CURRENT_LIST_DIR}/../components/mqtt/CMakeLists.txt")
    list(APPEND room_netlab_deps mqtt)
endif()
idf_component_register(SRCS "main.c" "room_apsta_session.c" "room_apsta_events.c" "room_apsta_task.c" "room_sec2_transport.c" "room_wifi_idf.c" "room_wifi_apsta_link.c" "room_wifi_identity_provider.c" "room_phone_channel.c" "room_sdk_stop.c" "room_network.c" "room_network_owner.c" "room_http_backend.c" "room_http_idf_driver.c" "room_http_idf_peer.c" "room_wifi_secure_store.c" "../src/sht40.c" "../src/room_measure.c" "../src/room_cloud_queue.c" "../src/room_mqtt_owner.c" "../src/room_mqtt_sample.c" "../src/room_mqtt_handoff.c" "../src/room_mqtt_exchange.c" "../src/room_mqtt_boot_lease.c" "room_mqtt_handoff_idf.c" "room_sensor_service.c"
    INCLUDE_DIRS "../src" REQUIRES esp_driver_i2c esp_timer freertos log nvs_flash esp_driver_gpio esp_wifi esp_netif esp_event efuse esp_partition nvs_sec_provider protocomm esp_http_server esp_https_server app_update mbedtls esp-tls esp_hw_support esp_driver_usb_serial_jtag lwip ${room_netlab_deps})

# Experimental footprint only: retain the uncalled API in the link map.
# Default startup passes no setup backend; no listener or credential provisioner.
target_link_libraries(${COMPONENT_LIB} INTERFACE
    "-Wl,-u,room_sec2_transport_start"
    "-Wl,-u,room_sec2_transport_exchange"
    "-Wl,-u,room_sec2_transport_finish"
    "-Wl,-u,room_sec2_transport_destroy"
    "-Wl,-u,room_apsta_task_bind"
    "-Wl,-u,room_apsta_task_open"
    "-Wl,-u,room_apsta_task_poll"
    "-Wl,-u,room_apsta_task_packet"
    "-Wl,-u,room_apsta_task_sent"
    "-Wl,-u,room_apsta_task_close"
    "-Wl,-u,room_apsta_events_unbind"
    "-Wl,-u,room_wifi_apsta_link_bind"
    "-Wl,-u,room_wifi_apsta_link_init_missing"
    "-Wl,-u,room_wifi_identity_provider_init"
    "-Wl,-u,room_wifi_apsta_link_attach_io"
    "-Wl,-u,room_sdk_stop_bind"
    "-Wl,-u,room_sdk_stop_request"
    "-Wl,-u,room_sdk_stop_poll")


if(CONFIG_ROOM_WITH_ADMIN_HTTPS OR CONFIG_ROOM_WITH_CLOUD OR CONFIG_ROOM_WITH_EXTERNAL_MQTT OR CONFIG_ROOM_WITH_COMPAT_MQTT)
    target_sources(${COMPONENT_LIB} PRIVATE "room_network_services.c" "room_service_config.c")
endif()
if(CONFIG_ROOM_WITH_ADMIN_HTTPS)
    target_sources(${COMPONENT_LIB} PRIVATE "room_web.c" "../src/room_admin_policy.c")
endif()
if(CONFIG_ROOM_WITH_CLOUD OR CONFIG_ROOM_WITH_EXTERNAL_MQTT OR CONFIG_ROOM_WITH_COMPAT_MQTT)
    target_include_directories(${COMPONENT_LIB} PRIVATE "../experiments/telemetry")
endif()
if(CONFIG_ROOM_WITH_CLOUD)
    target_sources(${COMPONENT_LIB} PRIVATE "room_cloud_idf.c" "../experiments/telemetry/room_wire.c")
endif()
if(CONFIG_ROOM_WITH_EXTERNAL_MQTT)
    if(NOT EXISTS "${CMAKE_CURRENT_LIST_DIR}/../components/mqtt/CMakeLists.txt")
        message(FATAL_ERROR "External MQTT requires the separately pinned Espressif MQTT source")
    endif()
    target_sources(${COMPONENT_LIB} PRIVATE "room_mqtt_client.c")
endif()
if(CONFIG_ROOM_WITH_LOCAL_OTA)
    target_sources(${COMPONENT_LIB} PRIVATE "room_ota.c")
endif()
if(CONFIG_ROOM_OTA_QEMU_FIXTURE)
    target_sources(${COMPONENT_LIB} PRIVATE "room_ota_qemu_fixture.c")
endif()
if(CONFIG_ROOM_WITH_USB_COMMISSION)
    target_sources(${COMPONENT_LIB} PRIVATE "room_usb_commission.c")
endif()
if(CONFIG_ROOM_WITH_COMPAT_MQTT OR CONFIG_ROOM_WITH_EXTERNAL_MQTT)
    target_sources(${COMPONENT_LIB} PRIVATE "../experiments/telemetry/room_buderus.c")
endif()
if(CONFIG_ROOM_WITH_COMPAT_MQTT)
    target_sources(${COMPONENT_LIB} PRIVATE "room_compat_idf.c" "../src/smart_mqtt.c" "../src/room_compat_policy.c")
endif()
if(CONFIG_ROOM_COMPAT_QEMU_LOAD)
    target_sources(${COMPONENT_LIB} PRIVATE "room_compat_qemu_load.c")
endif()
if(CONFIG_ROOM_COMPAT_QEMU_TLS)
    target_sources(${COMPONENT_LIB} PRIVATE "room_compat_qemu_tls.c")
    target_compile_definitions(${COMPONENT_LIB} PRIVATE ROOM_COMPAT_QEMU_TLS_ONLY=1)
endif()
