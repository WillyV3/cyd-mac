cmake_minimum_required(VERSION 3.9)

project(Launcher)

if(NOT CMAKE_TOOLCHAIN_FILE)
    message(FATAL_ERROR "CMAKE_TOOLCHAIN_FILE must be set to Retro68 toolchain")
endif()

add_application(Launcher
    LauncherApp.c
    Resources.r
    TYPE "APPL"
    CREATOR "LNCH"
)
