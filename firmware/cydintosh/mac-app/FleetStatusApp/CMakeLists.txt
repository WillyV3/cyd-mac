cmake_minimum_required(VERSION 3.9)

project(FleetStatus)

if(NOT CMAKE_TOOLCHAIN_FILE)
    message(FATAL_ERROR "CMAKE_TOOLCHAIN_FILE must be set to Retro68 toolchain")
endif()

add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../common common)

add_application(FleetStatus
    FleetStatusApp.c
    Resources.r
    TYPE "APPL"
    CREATOR "FLST"
)

target_link_libraries(FleetStatus esp_ipc)
