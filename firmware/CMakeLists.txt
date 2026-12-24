cmake_minimum_required(VERSION 3.13)

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

include(pico_sdk_import.cmake)

project(scierie C CXX ASM)

pico_sdk_init()

add_executable(scierie
    main.cpp
    usb_descriptors.c
    usb_midi_host.c
    usb_midi_host_app_driver.c

    braids/analog_oscillator.cc
    braids/digital_oscillator.cc
    braids/macro_oscillator.cc
    braids/resources.cc
    stmlib/utils/random.cc
)

target_include_directories(scierie PUBLIC
    ${CMAKE_CURRENT_LIST_DIR}
)

target_compile_options(scierie PRIVATE
    -Wdouble-promotion
    -Wfloat-conversion
    -Wall
    -Wextra
    -mtune=cortex-m0plus
)

target_compile_definitions(scierie PRIVATE
    PICO_XOSC_STARTUP_DELAY_MULTIPLIER=64
)

target_link_libraries(scierie
    pico_unique_id
    pico_stdlib
    hardware_dma
    hardware_interp
    hardware_i2c
    hardware_pwm
    hardware_adc
    hardware_spi
    pico_multicore
    hardware_sync
    tinyusb_device
    tinyusb_host
    tinyusb_board
)

pico_add_extra_outputs(scierie)

pico_set_binary_type(scierie copy_to_ram)

pico_enable_stdio_usb(scierie 0)
pico_enable_stdio_uart(scierie 0)
