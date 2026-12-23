idf_component_register(SRCS "network_time.c"
                       INCLUDE_DIRS "include"
                       PRIV_REQUIRES internet_api esp_netif log)

# Without it, the clock is late by the travel time of the answer, 44 ms over LTE. ESP-IDF has no option for it.
idf_component_get_property(lwip lwip COMPONENT_LIB)
target_compile_definitions(${lwip} PRIVATE SNTP_COMP_ROUNDTRIP=1)
