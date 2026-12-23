idf_component_register(SRCS "system_meter.c"
                       INCLUDE_DIRS "include"
                       PRIV_REQUIRES freertos esp_system heap esp_driver_tsens log)
