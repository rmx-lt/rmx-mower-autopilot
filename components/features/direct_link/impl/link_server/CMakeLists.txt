idf_component_register(SRCS "link_server.c"
                       PRIV_REQUIRES direct_link_api storage_api logbook_api control_api access_point_driver link_encryption name_server page_server esp_http_server esp_timer freertos log lwip espressif__cjson)
