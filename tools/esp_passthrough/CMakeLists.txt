cmake_minimum_required(VERSION 3.13)

set(PICO_TINYUSB_PATH ${CMAKE_CURRENT_SOURCE_DIR}/../../lib/tinyusb)
set(PICO_BOARD adafruit_fruit_jam)
set(PICO_PLATFORM rp2350-arm-s)
include(../../pico_sdk_import.cmake)

project(esp_passthrough C CXX ASM)
pico_sdk_init()

add_executable(esp_passthrough
    main.c
    usb_descriptors.c
)

target_include_directories(esp_passthrough PRIVATE ${CMAKE_CURRENT_LIST_DIR})
target_link_libraries(esp_passthrough
    pico_stdlib
    hardware_uart
    hardware_irq
    tinyusb_device
    tinyusb_board
)

pico_add_extra_outputs(esp_passthrough)
