/**
  ******************************************************************************
  * @file    lan8742_conf.h
  * @brief   LAN8742 PHY configuration for NUCLEO-H7S3L8
  ******************************************************************************
  */
#ifndef LAN8742_CONF_H
#define LAN8742_CONF_H

#ifdef __cplusplus
 extern "C" {
#endif

#include "stm32h7rsxx_hal.h"

#define LAN8742_SW_RESET_TO    ((uint32_t)500U)
#define LAN8742_INIT_TO        ((uint32_t)2000U)
#define LAN8742_MAX_DEV_ADDR   ((uint32_t)31U)

#ifdef __cplusplus
}
#endif

#endif /* LAN8742_CONF_H */
