# main includes only the api headers and links the components that implement them.
idf_component_register(SRCS "main.c"
                       PRIV_REQUIRES motion_api drive_test_api motion_control test_runner battery_monitor flash_store)
