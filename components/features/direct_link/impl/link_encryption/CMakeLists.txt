idf_component_register(SRCS "link_encryption.c"
                       INCLUDE_DIRS "include"
                       REQUIRES esp_http_server
                       PRIV_REQUIRES certificate_api esp-tls esp_timer esp_system lwip log)
