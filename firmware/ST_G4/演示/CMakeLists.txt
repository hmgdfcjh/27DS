cmake_minimum_required(VERSION 3.20)

set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR arm)
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)

set(CMAKE_C_COMPILER arm-none-eabi-gcc)
set(CMAKE_ASM_COMPILER arm-none-eabi-gcc)
set(CMAKE_OBJCOPY arm-none-eabi-objcopy)
set(CMAKE_SIZE arm-none-eabi-size)

project(演示 C ASM)
set(FIRMWARE MCU27_Demo)

set(CPU_FLAGS
    -mcpu=cortex-m4
    -mthumb
    -mfpu=fpv4-sp-d16
    -mfloat-abi=hard
)

add_executable(${FIRMWARE}.elf
    startup_stm32g474.s
    src/main.c
    src/buck.c
    src/oled.c
)

target_include_directories(${FIRMWARE}.elf PRIVATE src)

target_compile_options(${FIRMWARE}.elf PRIVATE
    ${CPU_FLAGS}
    -O2
    -g3
    -ffreestanding
    -fno-tree-loop-distribute-patterns
    -Wall
    -Wextra
    -Werror
    -ffunction-sections
    -fdata-sections
    -fno-common
    $<$<COMPILE_LANGUAGE:C>:-std=c11>
)

# Use paths relative to the build directory for tools with limited Unicode support.
configure_file(stm32g474vet6.ld stm32g474vet6.ld COPYONLY)
set_property(TARGET ${FIRMWARE}.elf APPEND PROPERTY LINK_DEPENDS
    "${CMAKE_CURRENT_BINARY_DIR}/stm32g474vet6.ld")

target_link_options(${FIRMWARE}.elf PRIVATE
    ${CPU_FLAGS}
    -Tstm32g474vet6.ld
    -nostdlib
    -Wl,--gc-sections
    -Wl,-Map=${FIRMWARE}.map
    -Wl,--print-memory-usage
)

add_custom_command(TARGET ${FIRMWARE}.elf POST_BUILD
    COMMAND ${CMAKE_OBJCOPY} -O ihex $<TARGET_FILE_NAME:${FIRMWARE}.elf> ${FIRMWARE}.hex
    COMMAND ${CMAKE_OBJCOPY} -O binary $<TARGET_FILE_NAME:${FIRMWARE}.elf> ${FIRMWARE}.bin
    COMMAND ${CMAKE_SIZE} $<TARGET_FILE_NAME:${FIRMWARE}.elf>
)
