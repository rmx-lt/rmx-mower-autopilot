idf_component_register(SRCS "battery_monitor.c"
                       PRIV_REQUIRES battery_api storage_api battery_sensor_driver battery_level esp_timer freertos)
