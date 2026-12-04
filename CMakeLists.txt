cmake_minimum_required(VERSION 3.22)

#
# This file is generated only once,
# and is not re-generated if converter is called multiple times.
#
# User is free to modify the file as much as necessary
#

# Setup compiler settings
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS ON)


# Define the build type
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE "Debug")
endif()

# Set the project name
set(CMAKE_PROJECT_NAME oscilloscope-stm32)

# Enable compile command to ease indexing with e.g. clangd
set(CMAKE_EXPORT_COMPILE_COMMANDS TRUE)

# Core project settings
project(${CMAKE_PROJECT_NAME})
message("Build type: " ${CMAKE_BUILD_TYPE})

# Enable CMake support for ASM and C languages
enable_language(C ASM)

# Create an executable object type
add_executable(${CMAKE_PROJECT_NAME})

# Add STM32CubeMX generated sources
add_subdirectory(cmake/stm32cubemx)

# Link directories setup
target_link_directories(${CMAKE_PROJECT_NAME} PRIVATE
    # Add user defined library search paths
)

# Add sources to executable
target_sources(${CMAKE_PROJECT_NAME} PRIVATE
    # Add user sources here
    Src/app.c
    Src/newlib_lock.c
    Src/capture.c
    Src/shell.c
    Src/process_data.c 
    Src/trigger.c
    Src/graph.c
    Src/grab.c
    Src/data.c
    

    ${CMAKE_CURRENT_SOURCE_DIR}/Src/graphics/Adafruit_GFX.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Src/graphics/Adafruit_SPITFT.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Src/graphics/Adafruit_ST77xx.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Src/graphics/Adafruit_ST7735.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Src/graphics/Adafruit_ST7735_API.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Src/graphics/Print.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Src/graphics/Adafruit_seesaw.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Src/graphics/Adafruit_TFTShield18.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Src/graphics/Adafruit_TFTShield18_API.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Src/dwt_module.c
)

# Add include paths
target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE
    # Add user defined include paths
    ${CMAKE_CURRENT_SOURCE_DIR}/Inc/graphics
    ${CMAKE_CURRENT_SOURCE_DIR}/Inc

)

# Add project symbols (macros)
option(SCOPE_IRQ "dma and uart interrupts drive the scope, the cpu sleeps in between" OFF)
option(SCOPE_GF2 "copy each grab into a float array in mV for gf2's waveform viewer" ON)
option(SCOPE_TFT "drive the Adafruit 1.8in TFT shield, OFF runs the shell without one" ON)
target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE
    # Add user defined symbols
    SCOPE_IRQ=$<BOOL:${SCOPE_IRQ}>
    SCOPE_GF2=$<BOOL:${SCOPE_GF2}>
    SCOPE_TFT=$<BOOL:${SCOPE_TFT}>
)

# Remove wrong libob.a library dependency when using cpp files
list(REMOVE_ITEM CMAKE_C_IMPLICIT_LINK_LIBRARIES ob)

# Add linked libraries
target_link_libraries(${CMAKE_PROJECT_NAME}
    stm32cubemx

    # Add user defined libraries
)
