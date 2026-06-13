/**
  ******************************************************************************
  * @file    lwipopts.h
  * @brief   LwIP configuration for Secure OTA Application
  *          Based on STM32 LwIP TCP Echo Server example.
  *          Bare-metal (NO_SYS=1), DHCP enabled, hardware checksums.
  ******************************************************************************
  */
#ifndef __LWIPOPTS_H
#define __LWIPOPTS_H

#include "main.h"

#ifdef __cplusplus
 extern "C" {
#endif

/* STM32 specific */
#define WITH_RTOS 0
#define CHECKSUM_BY_HARDWARE 1

/* LwIP options */
#define LWIP_DHCP 1
#define ETH_RX_BUFFER_SIZE 1000
#define NO_SYS 1
#define SYS_LIGHTWEIGHT_PROT 0
#define MEM_ALIGNMENT 4
#define MEM_SIZE (16 * 1024)
/* NOTE: Do NOT define LWIP_RAM_HEAP_POINTER — let the linker place
   ram_heap[] inside .bss so it cannot overlap other BSS variables.
   Previous values (0x24040000, 0x24010000) both collided with
   either code or BSS, corrupting LwIP internals and breaking DHCP. */
#define MEMP_NUM_SYS_TIMEOUT 6
#define LWIP_SUPPORT_CUSTOM_PBUF 1
#define LWIP_ETHERNET 1
#define LWIP_DNS_SECURE 7

/* TCP tuning */
#define TCP_SND_QUEUELEN 9
#define TCP_SNDLOWAT 1071
#define TCP_SNDQUEUELOWAT 5
#define TCP_WND_UPDATE_THRESHOLD 536

/* Callbacks */
#define LWIP_NETIF_LINK_CALLBACK 1

/* Disable socket/netconn API (bare-metal raw API only) */
#define LWIP_NETCONN 0
#define LWIP_SOCKET 0
#define RECV_BUFSIZE_DEFAULT 2000000000

/* Disable stats for code size */
#define LWIP_STATS 0

/* Hardware checksum offload */
#define CHECKSUM_GEN_IP 0
#define CHECKSUM_GEN_UDP 0
#define CHECKSUM_GEN_TCP 0
#define CHECKSUM_GEN_ICMP6 0
#define CHECKSUM_CHECK_IP 0
#define CHECKSUM_CHECK_UDP 0
#define CHECKSUM_CHECK_TCP 0
#define CHECKSUM_CHECK_ICMP6 0

#ifdef __cplusplus
}
#endif

#endif /* __LWIPOPTS_H */
