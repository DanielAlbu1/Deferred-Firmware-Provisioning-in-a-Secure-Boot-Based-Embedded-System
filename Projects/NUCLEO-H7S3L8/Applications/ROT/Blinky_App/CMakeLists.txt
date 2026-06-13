cmake_minimum_required(VERSION 3.20)
project(Blinky_App C ASM)

# ==================== Sources ====================
set(APP_SOURCES
    ${CMAKE_CURRENT_SOURCE_DIR}/Src/main.c
    ${CMAKE_CURRENT_SOURCE_DIR}/Src/syscalls.c
    ${CMAKE_CURRENT_SOURCE_DIR}/Src/sysmem.c
    ${CMAKE_CURRENT_SOURCE_DIR}/Src/system_stm32h7rsxx.c
)

set(HAL_SOURCES
    ${HAL_DIR}/Src/stm32h7rsxx_hal.c
    ${HAL_DIR}/Src/stm32h7rsxx_hal_cortex.c
    ${HAL_DIR}/Src/stm32h7rsxx_hal_gpio.c
    ${HAL_DIR}/Src/stm32h7rsxx_hal_pwr.c
    ${HAL_DIR}/Src/stm32h7rsxx_hal_pwr_ex.c
    ${HAL_DIR}/Src/stm32h7rsxx_hal_rcc.c
    ${HAL_DIR}/Src/stm32h7rsxx_hal_rcc_ex.c
    ${HAL_DIR}/Src/stm32h7rsxx_hal_uart.c
)

set(STARTUP_SOURCE
    ${CMAKE_CURRENT_SOURCE_DIR}/Src/startup_stm32h7s3l8hx.s
)

# ==================== Target ====================
add_executable(${PROJECT_NAME}
    ${APP_SOURCES}
    ${HAL_SOURCES}
    ${STARTUP_SOURCE}
)

target_include_directories(${PROJECT_NAME} PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/Inc
    ${HAL_DIR}/Inc
    ${CMSIS_DIR}/Device/ST/STM32H7RSxx/Include
    ${CMSIS_DIR}/Include
    ${CMSIS_DIR}/Core/Include
)

target_compile_definitions(${PROJECT_NAME} PRIVATE
    STM32H7S3xx
    USE_HAL_DRIVER
)

target_compile_options(${PROJECT_NAME} PRIVATE
    -mcpu=cortex-m7
    -mfpu=fpv5-d16
    -mfloat-abi=hard
    -mthumb
    -Wall
    -fdata-sections
    -ffunction-sections
    -Os
)

set(LINKER_SCRIPT ${CMAKE_CURRENT_SOURCE_DIR}/STM32H7S3L8HXH_LoadAndRun.ld)

target_link_options(${PROJECT_NAME} PRIVATE
    -mcpu=cortex-m7
    -mfpu=fpv5-d16
    -mfloat-abi=hard
    -mthumb
    --specs=nosys.specs
    -T${LINKER_SCRIPT}
    -Wl,-Map=${PROJECT_NAME}.map,--cref
    -Wl,--gc-sections
    -Wl,--no-warn-rwx-segments
    -lm
)

set_target_properties(${PROJECT_NAME} PROPERTIES
    SUFFIX ".elf"
    LINK_DEPENDS ${LINKER_SCRIPT}
)

add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
    COMMAND ${CMAKE_OBJCOPY} -O binary $<TARGET_FILE:${PROJECT_NAME}> ${CMAKE_CURRENT_SOURCE_DIR}/Binary/Blinky_App.bin
    COMMAND ${CMAKE_SIZE} $<TARGET_FILE:${PROJECT_NAME}>
    COMMENT "Generating Blinky_App.bin"
)
