idf_component_register(SRCS "update_task.c"
                       PRIV_REQUIRES update_api firmware_file firmware_signature storage_api freertos esp_timer log esp_app_format esp_system)
