idf_component_register(SRCS "control_task.c"
                       PRIV_REQUIRES control_api motion_api battery_api gnss_api storage_api certificate_api internet_api update_api mower_mode control_message freertos esp_timer esp_app_format esp_system app_update)
