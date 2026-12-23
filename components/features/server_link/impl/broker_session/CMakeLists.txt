idf_component_register(SRCS "broker_session.c"
                       INCLUDE_DIRS "include"
                       PRIV_REQUIRES espressif__mqtt esp_event esp_system esp_timer freertos log mbedtls)
