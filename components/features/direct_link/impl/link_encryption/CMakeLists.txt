idf_component_register(SRCS "link_encryption.c"
                       INCLUDE_DIRS "include"
                       REQUIRES esp_http_server
                       PRIV_REQUIRES certificate_api connection_memory_api esp-tls esp_timer lwip log)
