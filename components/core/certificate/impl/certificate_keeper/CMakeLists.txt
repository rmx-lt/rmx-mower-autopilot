idf_component_register(SRCS "certificate_keeper.c"
                       PRIV_REQUIRES certificate_api storage_api certificate_check certificate_request bootloader_support freertos log)
