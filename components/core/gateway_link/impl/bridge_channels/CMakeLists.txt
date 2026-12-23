idf_component_register(SRCS "bridge_channels.c"
                       PRIV_REQUIRES gateway_link_api bridge_frame bridge_uart_driver freertos esp_timer log)
