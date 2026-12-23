idf_component_register(SRCS "page_server.c"
                       INCLUDE_DIRS "include"
                       PRIV_REQUIRES enrollment_api esp_http_server lwip)
