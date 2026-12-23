idf_component_register(SRCS "monitor_task.c"
                       INCLUDE_DIRS "include"
                       REQUIRES stream_table metric_table
                       PRIV_REQUIRES freertos)
