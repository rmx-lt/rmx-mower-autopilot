idf_component_register(SRCS "server_link_task.c"
                       PRIV_REQUIRES server_link_api server_state broker_session crash_sender certificate_api connection_memory_api control_api enrollment_api internet_api update_api logbook_api freertos esp_timer log)
