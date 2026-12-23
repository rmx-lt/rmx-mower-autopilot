idf_component_register(SRCS "internet_task.c"
                       PRIV_REQUIRES internet_api gateway_link_api modem_session network_time freertos esp_timer log)
