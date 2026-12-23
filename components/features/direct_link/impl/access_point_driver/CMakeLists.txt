idf_component_register(SRCS "access_point_driver.c"
                       INCLUDE_DIRS "include"
                       PRIV_REQUIRES freertos esp_wifi esp_netif esp_event log espressif__esp_hosted)
target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=rpc_slaveif_wifi_ap_get_sta_list")
