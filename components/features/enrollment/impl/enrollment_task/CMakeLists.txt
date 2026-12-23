idf_component_register(SRCS "enrollment_task.c"
                       PRIV_REQUIRES enrollment_api certificate_api control_api internet_api code_message code_page code_state server_request freertos esp_timer log)
