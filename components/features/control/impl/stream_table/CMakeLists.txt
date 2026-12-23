idf_component_register(SRCS "stream_table.c"
                       INCLUDE_DIRS "include"
                       REQUIRES metric_table
                       PRIV_REQUIRES espressif__cjson)
