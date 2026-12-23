idf_component_register(SRCS "motor_output_driver.c"
                       INCLUDE_DIRS "include"
                       PRIV_REQUIRES motor_bus esp_driver_gpio esp_hal_gpio esp_system esp_timer)
target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=esp_panic_handler")
