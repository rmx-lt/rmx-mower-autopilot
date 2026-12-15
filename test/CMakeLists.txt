# Host tests, without ESP-IDF:
# cmake -S test -B build/test -G Ninja && cmake --build build/test && ctest --test-dir build/test --output-on-failure
cmake_minimum_required(VERSION 3.22)
project(host_tests C)
set(CMAKE_C_STANDARD 17)
add_compile_options(-Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -Werror)
enable_testing()
find_package(Threads REQUIRED)

get_filename_component(ROOT ${CMAKE_CURRENT_SOURCE_DIR} DIRECTORY)
file(GLOB COMPONENTS ${ROOT}/components/*/*/impl/*/*.c)
file(GLOB INCLUDES LIST_DIRECTORIES true ${ROOT}/components/*/*/*_api/include ${ROOT}/components/*/*/impl/*/include)

# The pure logic alone
add_executable(test_logic test_logic.c)
foreach(name shaft_motion wheel_control motor_guard battery_level test_command test_sequence)
    file(GLOB source ${ROOT}/components/*/*/impl/${name}/${name}.c)
    target_sources(test_logic PRIVATE ${source})
endforeach()
target_include_directories(test_logic PRIVATE ${INCLUDES})
target_link_libraries(test_logic PRIVATE m)
add_test(NAME logic COMMAND test_logic)

# The whole firmware against a simulated mower
add_library(firmware OBJECT ${COMPONENTS} ${ROOT}/main/main.c)
target_include_directories(firmware PRIVATE sim sim/include ${INCLUDES} ${ROOT}/main)
target_compile_options(firmware PRIVATE -include sim_console.h)
add_executable(test_firmware test_firmware.c sim/sim.c $<TARGET_OBJECTS:firmware>)
target_include_directories(test_firmware PRIVATE sim sim/include ${INCLUDES})
target_link_libraries(test_firmware PRIVATE Threads::Threads m)
add_test(NAME firmware COMMAND test_firmware)
