# Host tests, without ESP-IDF:
# cmake -S test -B build/test -G Ninja && cmake --build build/test && ctest --test-dir build/test --output-on-failure
cmake_minimum_required(VERSION 3.24)
cmake_policy(SET CMP0135 NEW)
project(host_tests C)
set(CMAKE_C_STANDARD 17)

# The version of ESP-IDF 6.1
include(FetchContent)
set(ENABLE_TESTING OFF CACHE BOOL "" FORCE)
set(ENABLE_PROGRAMS OFF CACHE BOOL "" FORCE)
FetchContent_Declare(mbedtls
    URL https://github.com/Mbed-TLS/mbedtls/releases/download/mbedtls-4.1.0/mbedtls-4.1.0.tar.bz2
    URL_HASH SHA256=377a09cf8eb81b5fb2707045e5522d5489d3309fed5006c9874e60558fc81d10
    EXCLUDE_FROM_ALL)
FetchContent_MakeAvailable(mbedtls)

add_compile_options(-Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -Werror)
enable_testing()
find_package(Threads REQUIRED)

get_filename_component(ROOT ${CMAKE_CURRENT_SOURCE_DIR} DIRECTORY)
file(GLOB COMPONENTS ${ROOT}/components/*/*/impl/*/*.c)
file(GLOB INCLUDES LIST_DIRECTORIES true ${ROOT}/components/*/*/*_api/include ${ROOT}/components/*/*/impl/*/include)

# The version of components/features/control/impl/control_message/idf_component.yml
FetchContent_Declare(cjson
    URL https://github.com/DaveGamble/cJSON/archive/refs/tags/v1.7.19.tar.gz
    URL_HASH SHA256=7fa616e3046edfa7a28a32d5f9eacfd23f92900fe1f8ccd988c1662f30454562
    SOURCE_SUBDIR none)
FetchContent_MakeAvailable(cjson)
add_library(cjson STATIC ${cjson_SOURCE_DIR}/cJSON.c)
target_compile_definitions(cjson PRIVATE CJSON_NESTING_LIMIT=16) # as in sdkconfig.defaults
target_include_directories(cjson SYSTEM PUBLIC ${cjson_SOURCE_DIR})

find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(CERTIFICATES ${CMAKE_CURRENT_BINARY_DIR}/certificates)
execute_process(COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/make_certificates.py ${CERTIFICATES} COMMAND_ERROR_IS_FATAL ANY)
add_compile_definitions(CERTIFICATES="${CERTIFICATES}")

set(FIRMWARE ${CMAKE_CURRENT_BINARY_DIR}/firmware)
execute_process(COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/make_firmware.py ${FIRMWARE} COMMAND_ERROR_IS_FATAL ANY)
file(READ ${FIRMWARE}/key.txt FIRMWARE_KEY)
add_compile_definitions(FIRMWARE="${FIRMWARE}" FIRMWARE_KEY_SHA256="${FIRMWARE_KEY}")

# The pure logic alone
add_executable(test_logic test_logic.c)
foreach(name shaft_motion wheel_control motor_guard battery_level test_command test_sequence mower_mode certificate_check certificate_request code_message code_page code_state name_answer gnss_message bridge_frame server_state metric_table axle_position caster_state caster_message stream_table kept_text_ring log_filter crash_message firmware_file firmware_signature)
    file(GLOB source ${ROOT}/components/*/*/impl/${name}/${name}.c)
    target_sources(test_logic PRIVATE ${source})
endforeach()
target_include_directories(test_logic PRIVATE sim ${INCLUDES})
target_link_libraries(test_logic PRIVATE cjson mbedx509 m)
add_test(NAME logic COMMAND test_logic)

# The whole firmware against a simulated mower
add_library(firmware OBJECT ${COMPONENTS} ${ROOT}/main/main.c)
target_include_directories(firmware PRIVATE sim sim/include ${INCLUDES} ${ROOT}/main)
target_compile_options(firmware PRIVATE -include sim_console.h)
target_link_libraries(firmware PRIVATE cjson mbedtls)
add_executable(test_firmware test_firmware.c sim/sim.c sim/sim_firmware.c sim/sim_gnss.c sim/sim_gateway.c sim/sim_modem_session.c sim/sim_server.c sim/sim_broker.c sim/sim_caster.c $<TARGET_OBJECTS:firmware>)
target_include_directories(test_firmware PRIVATE sim sim/include ${INCLUDES})
target_link_libraries(test_firmware PRIVATE Threads::Threads cjson mbedtls m)
add_test(NAME firmware COMMAND test_firmware)
add_test(NAME internet COMMAND test_firmware internet)
add_executable(test_update test_update.c sim/sim.c sim/sim_firmware.c sim/sim_gnss.c sim/sim_gateway.c sim/sim_modem_session.c sim/sim_server.c sim/sim_broker.c sim/sim_caster.c $<TARGET_OBJECTS:firmware>)
target_include_directories(test_update PRIVATE sim sim/include ${INCLUDES})
target_link_libraries(test_update PRIVATE Threads::Threads cjson mbedtls m)
add_test(NAME update COMMAND test_update)
add_test(NAME first_code COMMAND test_firmware first_code)
add_test(NAME lost_answer COMMAND test_firmware lost_answer)
add_test(NAME server COMMAND test_firmware server)
add_test(NAME server_commands COMMAND test_firmware server_commands)
add_test(NAME server_update COMMAND test_firmware server_update)
add_test(NAME update_corrections COMMAND test_firmware update_corrections)
add_test(NAME ntrip_settings COMMAND test_firmware ntrip_settings)
add_test(NAME corrections COMMAND test_firmware corrections)
add_test(NAME corrections_log COMMAND test_firmware corrections_log)
add_test(NAME corrections_pauses COMMAND test_firmware corrections_pauses)
add_test(NAME same_commands COMMAND test_firmware same_commands)
add_test(NAME server_drive COMMAND test_firmware server_drive)
add_test(NAME connection_memory COMMAND test_firmware connection_memory)
add_test(NAME condition COMMAND test_firmware condition)
add_test(NAME measurements COMMAND test_firmware measurements)
add_test(NAME place COMMAND test_firmware place)
add_test(NAME streams COMMAND test_firmware streams)
add_test(NAME logs COMMAND test_firmware logs)
add_test(NAME crash COMMAND test_firmware crash)
add_test(NAME crash_damaged COMMAND test_firmware crash_damaged)
add_test(NAME crash_update COMMAND test_firmware crash_update)
add_test(NAME crash_update_restart COMMAND test_firmware crash_update_restart) # with the flash of the test before
set_tests_properties(crash_update_restart PROPERTIES DEPENDS crash_update)
add_test(NAME events COMMAND test_firmware events)
add_test(NAME events_restart COMMAND test_firmware events_restart) # with the flash and the memory of the test before
set_tests_properties(events_restart PROPERTIES DEPENDS events)
add_test(NAME restart_over_link COMMAND test_firmware restart_command link)
add_test(NAME restart_over_server COMMAND test_firmware restart_command server)
add_test(NAME enrollment COMMAND test_firmware enrollment)
add_test(NAME restart COMMAND test_firmware restart) # with the flash of the test before
set_tests_properties(restart PROPERTIES DEPENDS enrollment)

add_executable(sim_mower sim_mower.c sim/sim.c sim/sim_firmware.c sim/sim_gnss.c sim/sim_gateway.c sim/sim_modem_session.c sim/sim_server.c sim/sim_broker.c sim/sim_caster.c $<TARGET_OBJECTS:firmware>)
target_include_directories(sim_mower PRIVATE sim sim/include ${INCLUDES})
target_link_libraries(sim_mower PRIVATE Threads::Threads cjson mbedtls m)
execute_process(COMMAND ${Python3_EXECUTABLE} -c "import websockets.sync" RESULT_VARIABLE no_websockets ERROR_QUIET)
if(no_websockets)
    message(WARNING "The test of tools/link_test.py is left out: this Python has no websockets")
else()
    add_test(NAME link_script COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/test_link_script.py $<TARGET_FILE:sim_mower> ${CERTIFICATES})
    add_test(NAME board_scripts COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/test_board_scripts.py $<TARGET_FILE:sim_mower> ${CERTIFICATES})
endif()

execute_process(COMMAND ${Python3_EXECUTABLE} -c "import espsecure" RESULT_VARIABLE no_espsecure ERROR_QUIET)
if(no_espsecure)
    message(WARNING "The test of tools/release.py is left out: this Python has no esptool")
else()
    add_test(NAME release COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/test_release.py ${FIRMWARE})
endif()
