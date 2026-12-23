idf_component_register(SRCS "log_keeper.c"
                       PRIV_REQUIRES logbook_api log_filter kept_text_api internet_api storage_api freertos esp_timer log)
