idf_component_register(SRCS "broker_session.c"
                       INCLUDE_DIRS "include"
                       PRIV_REQUIRES connection_memory_api espressif__mqtt esp_event esp_timer freertos log mbedtls)
