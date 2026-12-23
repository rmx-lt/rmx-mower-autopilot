idf_component_register(SRCS "gnss_receiver.c"
                       PRIV_REQUIRES gnss_api gnss_message gnss_uart_driver freertos esp_timer log)
