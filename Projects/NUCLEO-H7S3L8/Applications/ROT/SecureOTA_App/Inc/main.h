/**
  ******************************************************************************
  * @file    main.h
  * @author  Dissertation Project
  * @brief   Header for main.c - Secure OTA Update Application
  *          NUCLEO-H7S3L8 board
  ******************************************************************************
  */
#ifndef __MAIN_H
#define __MAIN_H

#ifdef __cplusplus
extern "C" {
#endif

#include "stm32h7rsxx_hal.h"

/* Firmware version - increment for OTA demo */
#define FW_VERSION_MAJOR  1
#define FW_VERSION_MINOR  0
#define FW_VERSION_PATCH  0
#define FW_VERSION_STR    "1.0.0"

/* LED Pins (NUCLEO-H7S3L8 Rev B02) */
#define LED_GREEN_Pin           GPIO_PIN_10
#define LED_GREEN_GPIO_Port     GPIOD
#define LED_YELLOW_Pin          GPIO_PIN_13
#define LED_YELLOW_GPIO_Port    GPIOD
#define LED_RED_Pin             GPIO_PIN_7
#define LED_RED_GPIO_Port       GPIOB

/* Network configuration (fallback static IP if DHCP fails) */
#define IP_ADDR0   ((uint8_t) 192U)
#define IP_ADDR1   ((uint8_t) 168U)
#define IP_ADDR2   ((uint8_t) 1U)
#define IP_ADDR3   ((uint8_t) 102U)

#define NETMASK_ADDR0   ((uint8_t) 255U)
#define NETMASK_ADDR1   ((uint8_t) 255U)
#define NETMASK_ADDR2   ((uint8_t) 255U)
#define NETMASK_ADDR3   ((uint8_t) 0U)

#define GW_ADDR0   ((uint8_t) 192U)
#define GW_ADDR1   ((uint8_t) 168U)
#define GW_ADDR2   ((uint8_t) 1U)
#define GW_ADDR3   ((uint8_t) 1U)

/* OTA Update Server Port */
#define OTA_SERVER_PORT         5000

void Error_Handler(void);

#ifdef __cplusplus
}
#endif

#endif /* __MAIN_H */
