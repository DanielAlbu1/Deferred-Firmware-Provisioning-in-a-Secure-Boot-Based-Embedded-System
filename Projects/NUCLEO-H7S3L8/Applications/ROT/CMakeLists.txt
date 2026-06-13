cmake_minimum_required(VERSION 3.20)

# Shared variables
set(FW_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../../../..)
set(DRIVERS_DIR ${FW_ROOT}/Drivers)
set(MIDDLEWARES_DIR ${FW_ROOT}/Middlewares)
set(HAL_DIR ${DRIVERS_DIR}/STM32H7RSxx_HAL_Driver)
set(CMSIS_DIR ${DRIVERS_DIR}/CMSIS)
set(BSP_DIR ${DRIVERS_DIR}/BSP/STM32H7RSxx_Nucleo)
set(EXTMEM_MGR_DIR ${MIDDLEWARES_DIR}/ST/STM32_ExtMem_Manager)
set(MCUBOOT_DIR ${MIDDLEWARES_DIR}/Third_Party/mcuboot)
set(MBEDCRYPTO_DIR ${MIDDLEWARES_DIR}/Third_Party/mbed-crypto)

project(NUCLEO-H7S3L8_ROT C ASM)

# Build all ROT sub-projects
add_subdirectory(STiROT_iLoader)
add_subdirectory(OEMiROT_Boot)
add_subdirectory(SecureOTA_App)
