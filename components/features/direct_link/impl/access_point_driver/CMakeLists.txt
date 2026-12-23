idf_component_register(SRCS "access_point_driver.c"
                       INCLUDE_DIRS "include"
                       PRIV_REQUIRES freertos esp_wifi esp_netif esp_event log espressif__esp_hosted)
