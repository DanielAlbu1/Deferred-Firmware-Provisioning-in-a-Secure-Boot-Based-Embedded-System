/**
  ******************************************************************************
  * @file    lwip.h
  * @brief   LwIP header for Secure OTA Application
  ******************************************************************************
  */
#ifndef __LWIP_H
#define __LWIP_H

#ifdef __cplusplus
 extern "C" {
#endif

#include "lwip/opt.h"
#include "lwip/mem.h"
#include "lwip/memp.h"
#include "netif/etharp.h"
#include "lwip/dhcp.h"
#include "lwip/timeouts.h"
#include "ethernetif.h"

extern ETH_HandleTypeDef heth;

void MX_LWIP_Init(void);

#if !WITH_RTOS
void MX_LWIP_Process(void);
void DHCP_Process(struct netif *netif);
void DHCP_Periodic_Handle(struct netif *netif);
#endif

#ifdef __cplusplus
}
#endif

#endif /* __LWIP_H */
