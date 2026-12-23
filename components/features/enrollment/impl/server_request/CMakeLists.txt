idf_component_register(SRCS "server_request.c"
                       INCLUDE_DIRS "include"
                       PRIV_REQUIRES esp_http_client esp_system mbedtls)
