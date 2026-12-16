idf_component_register(SRCS "name_server.c"
                       INCLUDE_DIRS "include"
                       PRIV_REQUIRES certificate_api name_answer lwip log)
