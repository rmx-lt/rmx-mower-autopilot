idf_component_register(SRCS "internet_task.c"
                       PRIV_REQUIRES internet_api gateway_link_api modem_session freertos esp_timer log)
