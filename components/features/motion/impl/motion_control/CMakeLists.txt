idf_component_register(SRCS "motion_control.c"
                       INCLUDE_DIRS "include"
                       PRIV_REQUIRES motion_api storage_api geometry_api motor_bus motor_output_driver encoder_driver shaft_motion wheel_control motor_guard freertos esp_timer esp_system log)
