# main includes only the api headers and links the components that implement them.
idf_component_register(SRCS "main.c"
                       PRIV_REQUIRES motion_api drive_test_api direct_link_api motion_control test_runner link_server battery_monitor flash_store)
