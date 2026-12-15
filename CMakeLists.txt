cmake_minimum_required(VERSION 3.22)

# espstack: search the folder of every feature and core group, and its impl/ folder, for components.
file(GLOB architecture_dirs LIST_DIRECTORIES true
     "${CMAKE_CURRENT_LIST_DIR}/components/features/*"
     "${CMAKE_CURRENT_LIST_DIR}/components/core/*"
     "${CMAKE_CURRENT_LIST_DIR}/components/features/*/impl"
     "${CMAKE_CURRENT_LIST_DIR}/components/core/*/impl")
set(EXTRA_COMPONENT_DIRS ${architecture_dirs})

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
idf_build_set_property(MINIMAL_BUILD ON)
project(rmx_mower_autopilot)
