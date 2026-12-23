idf_component_register(SRCS "modem_session.cpp"
                       INCLUDE_DIRS "include"
                       PRIV_REQUIRES gateway_link_api esp_netif esp_event freertos log lwip)
target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=ip4_input")
