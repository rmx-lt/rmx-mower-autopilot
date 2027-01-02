# main includes only the api headers and links the components that implement them.
idf_component_register(SRCS "main.c"
                       PRIV_REQUIRES motion_api drive_test_api direct_link_api control_api gnss_api gateway_link_api internet_api corrections_api update_api enrollment_api server_link_api motion_control control_task gnss_receiver bridge_channels internet_task corrections_task update_task firmware_place enrollment_task server_link_task test_runner link_server certificate_keeper bus_report battery_monitor flash_store geometry_table kept_text_ring memory_share logbook_api log_keeper crash_report_api crash_store)

target_linker_script(${COMPONENT_LIB} INTERFACE "start_memory.ld")
