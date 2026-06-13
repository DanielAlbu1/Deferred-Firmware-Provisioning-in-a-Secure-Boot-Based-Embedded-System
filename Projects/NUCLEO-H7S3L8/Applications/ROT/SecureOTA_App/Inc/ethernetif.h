/**
  ******************************************************************************
  * @file    ethernetif.h
  * @brief   Ethernet interface header for LwIP
  ******************************************************************************
  */
#ifndef __ETHERNETIF_H
#define __ETHERNETIF_H

#include "lwip/err.h"
#include "lwip/netif.h"

err_t ethernetif_init(struct netif *netif);
void ethernetif_input(struct netif *netif);
void ethernet_link_check_state(struct netif *netif);

u32_t sys_jiffies(void);
u32_t sys_now(void);

#endif /* __ETHERNETIF_H */
