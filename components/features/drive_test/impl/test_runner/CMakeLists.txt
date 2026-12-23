idf_component_register(SRCS "test_runner.c"
                       PRIV_REQUIRES drive_test_api motion_api battery_api gnss_api control_api storage_api certificate_api console_driver button_driver test_command test_sequence freertos esp_timer esp_app_format esp_system)
