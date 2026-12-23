idf_component_register(SRCS "corrections_task.c"
                       PRIV_REQUIRES corrections_api caster_state caster_message caster_session gnss_api internet_api storage_api logbook_api freertos esp_timer log)
