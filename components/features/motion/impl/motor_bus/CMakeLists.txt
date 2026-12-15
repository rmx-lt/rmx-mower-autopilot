idf_component_register(SRCS "motor_bus.c"
                       INCLUDE_DIRS "include"
                       PRIV_REQUIRES storage_api esp_driver_i2c log)
