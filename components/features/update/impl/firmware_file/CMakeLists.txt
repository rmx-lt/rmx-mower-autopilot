idf_component_register(SRCS "firmware_file.c"
                       INCLUDE_DIRS "include"
                       REQUIRES mbedtls
                       PRIV_REQUIRES espressif__cjson)
