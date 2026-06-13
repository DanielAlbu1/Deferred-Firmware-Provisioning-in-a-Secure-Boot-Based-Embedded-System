/**
  ******************************************************************************
  * @file    lwip.c
  * @brief   LwIP initialization and process for Secure OTA Application
  *          Based on STM32 LwIP TCP Echo Server example.
  ******************************************************************************
  */

#include "lwip.h"
#include "lwip/init.h"
#include "ethernetif.h"
#include "lwip/dhcp.h"
#include <stdio.h>
#include <string.h>

/* Private function prototypes */
static void ethernet_link_status_updated(struct netif *netif);
static void Ethernet_Link_Periodic_Handle(struct netif *netif);

/* DHCP Variables */
uint32_t DHCPfineTimer = 0;
uint32_t DHCPcoarseTimer = 0;

#if LWIP_DHCP
#define DHCP_OFF                   (uint8_t) 0
#define DHCP_START                 (uint8_t) 1
#define DHCP_WAIT_ADDRESS          (uint8_t) 2
#define DHCP_ADDRESS_ASSIGNED      (uint8_t) 3
#define DHCP_TIMEOUT               (uint8_t) 4
#define DHCP_LINK_DOWN             (uint8_t) 5
#define MAX_DHCP_TRIES  2
uint8_t DHCP_state = DHCP_OFF;
#endif

uint32_t EthernetLinkTimer;

/* Global variables */
struct netif gnetif;
ip4_addr_t ipaddr;
ip4_addr_t netmask;
ip4_addr_t gw;

#if LWIP_DHCP
/**
  * @brief  DHCP Process
  */
void DHCP_Process(struct netif *netif)
{
  ip_addr_t ipaddr;
  ip_addr_t netmask;
  ip_addr_t gw;
  struct dhcp *dhcp;
  uint8_t iptxt[20];

  switch (DHCP_state)
  {
    case DHCP_START:
    {
      printf("[NET]  Looking for DHCP server...\r\n");
      HAL_GPIO_WritePin(LED_GREEN_GPIO_Port, LED_GREEN_Pin, GPIO_PIN_RESET);
      HAL_GPIO_WritePin(LED_YELLOW_GPIO_Port, LED_YELLOW_Pin, GPIO_PIN_RESET);
      ip_addr_set_zero_ip4(&netif->ip_addr);
      ip_addr_set_zero_ip4(&netif->netmask);
      ip_addr_set_zero_ip4(&netif->gw);
      dhcp_start(netif);
      DHCP_state = DHCP_WAIT_ADDRESS;
    }
    break;

    case DHCP_WAIT_ADDRESS:
    {
      if (dhcp_supplied_address(netif))
      {
        DHCP_state = DHCP_ADDRESS_ASSIGNED;
        sprintf((char *)iptxt, "%s", ip4addr_ntoa(netif_ip4_addr(netif)));
        printf("[NET]  DHCP assigned IP: %s\r\n", iptxt);
        HAL_GPIO_WritePin(LED_GREEN_GPIO_Port, LED_GREEN_Pin, GPIO_PIN_SET);
        HAL_GPIO_WritePin(LED_YELLOW_GPIO_Port, LED_YELLOW_Pin, GPIO_PIN_RESET);
      }
      else
      {
        dhcp = (struct dhcp *)netif_get_client_data(netif, LWIP_NETIF_CLIENT_DATA_INDEX_DHCP);

        if (dhcp->tries > MAX_DHCP_TRIES)
        {
          DHCP_state = DHCP_TIMEOUT;

          /* Fall back to static IP */
          IP_ADDR4(&ipaddr, IP_ADDR0, IP_ADDR1, IP_ADDR2, IP_ADDR3);
          IP_ADDR4(&netmask, NETMASK_ADDR0, NETMASK_ADDR1, NETMASK_ADDR2, NETMASK_ADDR3);
          IP_ADDR4(&gw, GW_ADDR0, GW_ADDR1, GW_ADDR2, GW_ADDR3);
          netif_set_addr(netif, &ipaddr, &netmask, &gw);

          sprintf((char *)iptxt, "%s", ip4addr_ntoa(netif_ip4_addr(netif)));
          printf("[NET]  DHCP timeout! Static IP: %s\r\n", iptxt);
          HAL_GPIO_WritePin(LED_GREEN_GPIO_Port, LED_GREEN_Pin, GPIO_PIN_SET);
          HAL_GPIO_WritePin(LED_YELLOW_GPIO_Port, LED_YELLOW_Pin, GPIO_PIN_RESET);
        }
      }
    }
    break;

    case DHCP_LINK_DOWN:
    {
      DHCP_state = DHCP_OFF;
      printf("[NET]  Ethernet link down\r\n");
      HAL_GPIO_WritePin(LED_GREEN_GPIO_Port, LED_GREEN_Pin, GPIO_PIN_RESET);
      HAL_GPIO_WritePin(LED_YELLOW_GPIO_Port, LED_YELLOW_Pin, GPIO_PIN_SET);
    }
    break;

    default:
      break;
  }
}

/**
  * @brief  DHCP periodic check (every 500ms)
  */
void DHCP_Periodic_Handle(struct netif *netif)
{
  if (HAL_GetTick() - DHCPfineTimer >= DHCP_FINE_TIMER_MSECS)
  {
    DHCPfineTimer = HAL_GetTick();
    DHCP_Process(netif);
  }
}
#endif /* LWIP_DHCP */

/**
  * @brief  LwIP initialization
  */
void MX_LWIP_Init(void)
{
  /* Initialize the LwIP stack (bare-metal, no RTOS) */
  lwip_init();

  /* IP addresses initialization with DHCP */
  ipaddr.addr = 0;
  netmask.addr = 0;
  gw.addr = 0;

  /* Add the network interface */
  netif_add(&gnetif, &ipaddr, &netmask, &gw, NULL, &ethernetif_init, &ethernet_input);

  /* Register as default interface */
  netif_set_default(&gnetif);

  /* Set the link callback before checking initial state */
  netif_set_link_callback(&gnetif, ethernet_link_status_updated);

  /* Check initial link state */
  if (netif_is_link_up(&gnetif))
  {
    netif_set_up(&gnetif);
  }
  else
  {
    netif_set_down(&gnetif);
  }

  ethernet_link_status_updated(&gnetif);
}

/**
  * @brief  Ethernet Link periodic check (every 100ms)
  */
static void Ethernet_Link_Periodic_Handle(struct netif *netif)
{
  if (HAL_GetTick() - EthernetLinkTimer >= 100)
  {
    EthernetLinkTimer = HAL_GetTick();
    ethernet_link_check_state(netif);
  }
}

/**
  * @brief  LwIP process function - call from main loop
  */
void MX_LWIP_Process(void)
{
  ethernetif_input(&gnetif);

  /* Handle timeouts */
  sys_check_timeouts();

  Ethernet_Link_Periodic_Handle(&gnetif);

#if LWIP_DHCP
  DHCP_Periodic_Handle(&gnetif);
#endif
}

/**
  * @brief  Notify link status change
  */
static void ethernet_link_status_updated(struct netif *netif)
{
  if (netif_is_link_up(netif))
  {
    netif_set_up(netif);
#if LWIP_DHCP
    DHCP_state = DHCP_START;
#endif
  }
  else
  {
    netif_set_down(netif);
#if LWIP_DHCP
    DHCP_state = DHCP_LINK_DOWN;
#endif
  }
}
