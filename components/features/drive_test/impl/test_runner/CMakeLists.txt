idf_component_register(SRCS "test_runner.c"
                       PRIV_REQUIRES drive_test_api motion_api battery_api gnss_api control_api storage_api console_driver button_driver gateway_link_api internet_api corrections_api server_link_api logbook_api test_command test_sequence modem_test freertos esp_timer esp_app_format esp_system)
