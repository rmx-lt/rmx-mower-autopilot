idf_component_register(SRCS "motor_output_driver.c"
                       INCLUDE_DIRS "include"
                       PRIV_REQUIRES motor_bus esp_driver_gpio esp_timer)
