idf_component_register(SRCS "modem_session.cpp"
                       INCLUDE_DIRS "include"
                       PRIV_REQUIRES gateway_link_api esp_netif esp_event freertos log lwip)
