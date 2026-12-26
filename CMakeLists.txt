cmake_minimum_required(VERSION 3.21)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
project(BotAI VERSION 1.0.0)

add_library(${PROJECT_NAME} SHARED src/main.cpp src/BotAI.cpp src/MacroManager.cpp)

if (NOT DEFINED ENV{GEODE_SDK})
    message(FATAL_ERROR "Variabile GEODE_SDK non trovata")
endif()
add_subdirectory($ENV{GEODE_SDK} ${CMAKE_CURRENT_BINARY_DIR}/geode)
CPMAddPackage("gh:maxnut/GDReplayFormat#gdr2")   # libreria ufficiale GDR2
target_link_libraries(${PROJECT_NAME} libGDR)
setup_geode_mod(${PROJECT_NAME})
