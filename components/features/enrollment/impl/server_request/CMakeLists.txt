idf_component_register(SRCS "server_request.c"
                       INCLUDE_DIRS "include"
                       PRIV_REQUIRES connection_memory_api esp_http_client mbedtls)
