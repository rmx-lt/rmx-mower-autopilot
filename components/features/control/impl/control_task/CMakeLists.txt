idf_component_register(SRCS "control_task.c"
                       PRIV_REQUIRES control_api motion_api battery_api gnss_api storage_api certificate_api internet_api corrections_api gateway_link_api mower_mode control_message metric_table monitor_task kept_text_api logbook_api crash_report_api axle_position geometry_api system_meter freertos esp_timer esp_app_format esp_system app_update log)
