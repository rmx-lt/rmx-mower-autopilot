idf_component_register(SRCS "crash_sender.c"
                       INCLUDE_DIRS "include"
                       PRIV_REQUIRES crash_message crash_report_api control_api storage_api freertos log)
