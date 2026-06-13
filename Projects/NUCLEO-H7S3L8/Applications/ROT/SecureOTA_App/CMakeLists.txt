cmake_minimum_required(VERSION 3.20)
project(SecureOTA_App C ASM)

# LwIP paths
set(LWIP_DIR ${MIDDLEWARES_DIR}/Third_Party/LwIP)
set(LWIP_SRC ${LWIP_DIR}/src)
set(LAN8742_DIR ${DRIVERS_DIR}/BSP/Components/lan8742)
set(MBEDCRYPTO_DIR ${MIDDLEWARES_DIR}/Third_Party/mbed-crypto)

# ==================== Application sources ====================
set(APP_SOURCES
    ${CMAKE_CURRENT_SOURCE_DIR}/Src/main.c
    ${CMAKE_CURRENT_SOURCE_DIR}/Src/lwip.c
    ${CMAKE_CURRENT_SOURCE_DIR}/Src/ethernetif.c
    ${CMAKE_CURRENT_SOURCE_DIR}/Src/ota_update.c
    ${CMAKE_CURRENT_SOURCE_DIR}/Src/crypto_verify.c
    ${CMAKE_CURRENT_SOURCE_DIR}/Src/stm32h7rsxx_it.c
    ${CMAKE_CURRENT_SOURCE_DIR}/Src/stm32h7rsxx_hal_msp.c
    ${CMAKE_CURRENT_SOURCE_DIR}/Src/system_stm32h7rsxx.c
)

# ==================== HAL Driver sources ====================
set(HAL_SOURCES
    ${HAL_DIR}/Src/stm32h7rsxx_hal.c
    ${HAL_DIR}/Src/stm32h7rsxx_hal_cortex.c
    ${HAL_DIR}/Src/stm32h7rsxx_hal_dma.c
    ${HAL_DIR}/Src/stm32h7rsxx_hal_dma_ex.c
    ${HAL_DIR}/Src/stm32h7rsxx_hal_eth.c
    ${HAL_DIR}/Src/stm32h7rsxx_hal_eth_ex.c
    ${HAL_DIR}/Src/stm32h7rsxx_hal_exti.c
    ${HAL_DIR}/Src/stm32h7rsxx_hal_flash.c
    ${HAL_DIR}/Src/stm32h7rsxx_hal_flash_ex.c
    ${HAL_DIR}/Src/stm32h7rsxx_hal_gpio.c
    ${HAL_DIR}/Src/stm32h7rsxx_hal_pwr.c
    ${HAL_DIR}/Src/stm32h7rsxx_hal_pwr_ex.c
    ${HAL_DIR}/Src/stm32h7rsxx_hal_rcc.c
    ${HAL_DIR}/Src/stm32h7rsxx_hal_rcc_ex.c
    ${HAL_DIR}/Src/stm32h7rsxx_hal_uart.c
    ${HAL_DIR}/Src/stm32h7rsxx_hal_uart_ex.c
    ${HAL_DIR}/Src/stm32h7rsxx_hal_xspi.c
    ${HAL_DIR}/Src/stm32h7rsxx_hal_hash.c
)

# ==================== mbed-crypto (ECDSA-P256 verify) ====================
set(MBEDCRYPTO_SOURCES
    ${MBEDCRYPTO_DIR}/library/bignum.c
    ${MBEDCRYPTO_DIR}/library/bignum_core.c
    ${MBEDCRYPTO_DIR}/library/bignum_mod.c
    ${MBEDCRYPTO_DIR}/library/bignum_mod_raw.c
    ${MBEDCRYPTO_DIR}/library/ecp.c
    ${MBEDCRYPTO_DIR}/library/ecp_curves.c
    ${MBEDCRYPTO_DIR}/library/ecdsa.c
    ${MBEDCRYPTO_DIR}/library/asn1parse.c
    ${MBEDCRYPTO_DIR}/library/asn1write.c
    ${MBEDCRYPTO_DIR}/library/md.c
    ${MBEDCRYPTO_DIR}/library/sha256.c
    ${MBEDCRYPTO_DIR}/library/platform_util.c
    ${MBEDCRYPTO_DIR}/library/platform.c
    ${MBEDCRYPTO_DIR}/library/constant_time.c
    ${MBEDCRYPTO_DIR}/library/memory_buffer_alloc.c
)

# ==================== LAN8742 PHY driver ====================
set(PHY_SOURCES
    ${LAN8742_DIR}/lan8742.c
)

# ==================== LwIP stack sources ====================
set(LWIP_CORE_SOURCES
    ${LWIP_SRC}/core/def.c
    ${LWIP_SRC}/core/inet_chksum.c
    ${LWIP_SRC}/core/init.c
    ${LWIP_SRC}/core/ip.c
    ${LWIP_SRC}/core/mem.c
    ${LWIP_SRC}/core/memp.c
    ${LWIP_SRC}/core/netif.c
    ${LWIP_SRC}/core/pbuf.c
    ${LWIP_SRC}/core/stats.c
    ${LWIP_SRC}/core/sys.c
    ${LWIP_SRC}/core/tcp.c
    ${LWIP_SRC}/core/tcp_in.c
    ${LWIP_SRC}/core/tcp_out.c
    ${LWIP_SRC}/core/timeouts.c
    ${LWIP_SRC}/core/udp.c

)

set(LWIP_IPV4_SOURCES
    ${LWIP_SRC}/core/ipv4/acd.c
    ${LWIP_SRC}/core/ipv4/dhcp.c
    ${LWIP_SRC}/core/ipv4/etharp.c
    ${LWIP_SRC}/core/ipv4/icmp.c
    ${LWIP_SRC}/core/ipv4/ip4.c
    ${LWIP_SRC}/core/ipv4/ip4_addr.c
    ${LWIP_SRC}/core/ipv4/ip4_frag.c
)

set(LWIP_NETIF_SOURCES
    ${LWIP_SRC}/netif/ethernet.c
)

set(LWIP_SOURCES
    ${LWIP_CORE_SOURCES}
    ${LWIP_IPV4_SOURCES}
    ${LWIP_NETIF_SOURCES}
)

# ==================== Syscalls / startup ====================
set(SYSCALL_SOURCES
    ${CMAKE_CURRENT_SOURCE_DIR}/Src/syscalls.c
    ${CMAKE_CURRENT_SOURCE_DIR}/Src/sysmem.c
)

set(STARTUP_SOURCE
    ${CMAKE_CURRENT_SOURCE_DIR}/Src/startup_stm32h7s3l8hx.s
)

# ==================== Build target ====================
add_executable(${PROJECT_NAME}
    ${APP_SOURCES}
    ${HAL_SOURCES}
    ${PHY_SOURCES}
    ${LWIP_SOURCES}
    ${MBEDCRYPTO_SOURCES}
    ${SYSCALL_SOURCES}
    ${STARTUP_SOURCE}
)

target_include_directories(${PROJECT_NAME} PRIVATE
    # Application headers
    ${CMAKE_CURRENT_SOURCE_DIR}/Inc
    # HAL
    ${HAL_DIR}/Inc
    ${HAL_DIR}/Inc/Legacy
    # CMSIS
    ${CMSIS_DIR}/Device/ST/STM32H7RSxx/Include
    ${CMSIS_DIR}/Include
    ${CMSIS_DIR}/Core/Include
    # BSP
    ${BSP_DIR}
    # LAN8742
    ${LAN8742_DIR}
    # LwIP
    ${LWIP_SRC}/include
    ${LWIP_DIR}/system
    # mbed-crypto
    ${MBEDCRYPTO_DIR}/include
)

target_compile_definitions(${PROJECT_NAME} PRIVATE
    STM32
    USE_HAL_DRIVER
    STM32H7S3xx
    NUCLEO_H7S3L8
    STM32H7S3L8HxH
    MBEDTLS_CONFIG_FILE=\"mbedtls_user_config.h\"
    MBEDTLS_ALLOW_PRIVATE_ACCESS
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

# Linker script
# For production (ext flash via MCE): STM32H7S3L8HXH_SecureOTA.ld
# For standalone test (int flash):    STM32H7S3L8HXH_IntFlash_Test.ld
# For OEMiROT Load&Run (SRAM3):      STM32H7S3L8HXH_LoadAndRun.ld
# For RAM debug (all in AXI SRAM):    STM32H7S3L8HXH_RAM_Debug.ld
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

# Post-build: generate .bin and .hex
add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
    COMMAND ${CMAKE_OBJCOPY} -O binary $<TARGET_FILE:${PROJECT_NAME}> ${CMAKE_CURRENT_SOURCE_DIR}/Binary/SecureOTA_App.bin
    COMMAND ${CMAKE_OBJCOPY} -O ihex $<TARGET_FILE:${PROJECT_NAME}> ${PROJECT_NAME}.hex
    COMMAND ${CMAKE_SIZE} $<TARGET_FILE:${PROJECT_NAME}>
    COMMENT "Generating SecureOTA_App.bin and .hex"
)
