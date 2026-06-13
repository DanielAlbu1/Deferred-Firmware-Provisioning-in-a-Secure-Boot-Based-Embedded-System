/**
  ******************************************************************************
  * @file    ethernetif.c
  * @brief   Ethernet interface for LwIP - NUCLEO-H7S3L8 with LAN8742 PHY
  *          Based on STM32 LwIP TCP Echo Server example (zero-copy mode)
  ******************************************************************************
  */

#include "main.h"
#include "lwip/opt.h"
#include "lwip/mem.h"
#include "lwip/memp.h"
#include "lwip/timeouts.h"
#include "netif/ethernet.h"
#include "netif/etharp.h"
#include "lwip/ethip6.h"
#include "ethernetif.h"
#include "lan8742.h"
#include <string.h>
#include <stdio.h>

/* Network interface name */
#define IFNAME0 's'
#define IFNAME1 't'

/* ETH Setting */
#define ETH_DMA_TRANSMIT_TIMEOUT               ( 20U )
#define ETH_TX_BUFFER_MAX             ((ETH_TX_DESC_CNT) * 2U)

/* Data Type Definitions */
typedef enum
{
  RX_ALLOC_OK       = 0x00,
  RX_ALLOC_ERROR    = 0x01
} RxAllocStatusTypeDef;

typedef struct
{
  struct pbuf_custom pbuf_custom;
  uint8_t buff[(ETH_RX_BUFFER_SIZE + 31) & ~31] __ALIGNED(32);
} RxBuff_t;

/* Memory Pool Declaration */
#define ETH_RX_BUFFER_CNT             12U
LWIP_MEMPOOL_DECLARE(RX_POOL, ETH_RX_BUFFER_CNT, sizeof(RxBuff_t), "Zero-copy RX PBUF pool");

/* Variable Definitions */
static uint8_t RxAllocStatus;

#if defined ( __GNUC__ ) || defined ( __ARMCC_VERSION )
ETH_DMADescTypeDef DMARxDscrTab[ETH_RX_DESC_CNT] __attribute__((section(".RxDescripSection")));
ETH_DMADescTypeDef DMATxDscrTab[ETH_TX_DESC_CNT] __attribute__((section(".TxDescripSection")));
#elif defined ( __ICCARM__ )
#pragma location=0x24020000
ETH_DMADescTypeDef  DMARxDscrTab[ETH_RX_DESC_CNT];
#pragma location=0x24020080
ETH_DMADescTypeDef  DMATxDscrTab[ETH_TX_DESC_CNT];
#endif

#if defined ( __GNUC__ )
__attribute__((section(".Rx_PoolSection"))) extern u8_t memp_memory_RX_POOL_base[];
#elif defined ( __ICCARM__ )
#pragma location = 0x24020100
extern u8_t memp_memory_RX_POOL_base[];
#endif

/* Global Ethernet handle */
ETH_HandleTypeDef heth;
ETH_TxPacketConfigTypeDef TxConfig;

/* PHY driver */
int32_t ETH_PHY_IO_Init(void);
int32_t ETH_PHY_IO_DeInit(void);
int32_t ETH_PHY_IO_ReadReg(uint32_t DevAddr, uint32_t RegAddr, uint32_t *pRegVal);
int32_t ETH_PHY_IO_WriteReg(uint32_t DevAddr, uint32_t RegAddr, uint32_t RegVal);
int32_t ETH_PHY_IO_GetTick(void);

lan8742_Object_t LAN8742;
lan8742_IOCtx_t  LAN8742_IOCtx = {ETH_PHY_IO_Init,
                                  ETH_PHY_IO_DeInit,
                                  ETH_PHY_IO_WriteReg,
                                  ETH_PHY_IO_ReadReg,
                                  ETH_PHY_IO_GetTick};

void pbuf_free_custom(struct pbuf *p);

/*******************************************************************************
                       LL Driver Interface ( LwIP stack --> ETH)
*******************************************************************************/
/* Debug checkpoint macro - same location as main.c */
#define ETH_CP(n) (*(volatile uint32_t *)0x2402FF40 = (n))

/* Diagnostic memory block at 0x2402FF00 - readable via SWD */
#define DIAG_BASE          0x2402FF00
#define DIAG_GSTATE        (*(volatile uint32_t *)(DIAG_BASE + 0x00))  /* heth.gState */
#define DIAG_START_RES     (*(volatile uint32_t *)(DIAG_BASE + 0x04))  /* HAL_ETH_Start result */
#define DIAG_TX_CALLS      (*(volatile uint32_t *)(DIAG_BASE + 0x08))  /* low_level_output call count */
#define DIAG_TX_LAST_RES   (*(volatile uint32_t *)(DIAG_BASE + 0x0C))  /* last HAL_ETH_Transmit result */
#define DIAG_PHY_LINK      (*(volatile uint32_t *)(DIAG_BASE + 0x10))  /* PHYLinkState */
#define DIAG_NETIF_FLAGS   (*(volatile uint32_t *)(DIAG_BASE + 0x14))  /* netif->flags */
#define DIAG_HAL_INIT_RES  (*(volatile uint32_t *)(DIAG_BASE + 0x18))  /* HAL_ETH_Init result */
#define DIAG_PHY_INIT_RES  (*(volatile uint32_t *)(DIAG_BASE + 0x1C))  /* LAN8742_Init result */
#define DIAG_TX_LAST_LEN   (*(volatile uint32_t *)(DIAG_BASE + 0x20))  /* last TX packet length */
#define DIAG_LINK_CHANGED  (*(volatile uint32_t *)(DIAG_BASE + 0x24))  /* link changed count */
#define DIAG_RX_CALLS      (*(volatile uint32_t *)(DIAG_BASE + 0x28))  /* ethernetif_input call count */
#define DIAG_RX_PACKETS    (*(volatile uint32_t *)(DIAG_BASE + 0x2C))  /* packets received count */
#define DIAG_RX_ALLOC_ERR  (*(volatile uint32_t *)(DIAG_BASE + 0x30))  /* RX alloc error count */
#define DIAG_RX_READ_RES   (*(volatile uint32_t *)(DIAG_BASE + 0x34))  /* HAL_ETH_ReadData last result */

static void diag_init(void)
{
  /* Zero-init the entire diagnostic block (not in .bss, so not auto-zeroed) */
  for (int i = 0; i < 16; i++)
    ((volatile uint32_t *)DIAG_BASE)[i] = 0;
}

static void low_level_init(struct netif *netif)
{
  HAL_StatusTypeDef hal_eth_init_status = HAL_OK;
  uint8_t MACAddr[6];

  ETH_CP(0xB0);
  diag_init();

  heth.Instance = ETH;
  MACAddr[0] = 0x00;
  MACAddr[1] = 0x80;
  MACAddr[2] = 0xE1;
  MACAddr[3] = 0x00;
  MACAddr[4] = 0x00;
  MACAddr[5] = 0x00;
  heth.Init.MACAddr = &MACAddr[0];
  heth.Init.MediaInterface = HAL_ETH_RMII_MODE;
  heth.Init.TxDesc = DMATxDscrTab;
  heth.Init.RxDesc = DMARxDscrTab;
  heth.Init.RxBuffLen = 1000;

  ETH_CP(0xB1);
  hal_eth_init_status = HAL_ETH_Init(&heth);
  DIAG_HAL_INIT_RES = (uint32_t)hal_eth_init_status;
  DIAG_GSTATE = heth.gState;
  ETH_CP(0xB2);

  memset(&TxConfig, 0, sizeof(ETH_TxPacketConfigTypeDef));
  TxConfig.Attributes = ETH_TX_PACKETS_FEATURES_CSUM | ETH_TX_PACKETS_FEATURES_CRCPAD;
  TxConfig.ChecksumCtrl = ETH_CHECKSUM_IPHDR_PAYLOAD_INSERT_PHDR_CALC;
  TxConfig.CRCPadCtrl = ETH_CRC_PAD_INSERT;

  /* Initialize the RX POOL */
  LWIP_MEMPOOL_INIT(RX_POOL);

#if LWIP_ARP || LWIP_ETHERNET
  netif->hwaddr_len = ETH_HWADDR_LEN;
  netif->hwaddr[0] = heth.Init.MACAddr[0];
  netif->hwaddr[1] = heth.Init.MACAddr[1];
  netif->hwaddr[2] = heth.Init.MACAddr[2];
  netif->hwaddr[3] = heth.Init.MACAddr[3];
  netif->hwaddr[4] = heth.Init.MACAddr[4];
  netif->hwaddr[5] = heth.Init.MACAddr[5];

  netif->mtu = ETH_MAX_PAYLOAD;

#if LWIP_ARP
  netif->flags |= NETIF_FLAG_BROADCAST | NETIF_FLAG_ETHARP;
#else
  netif->flags |= NETIF_FLAG_BROADCAST;
#endif

  /* Set PHY IO functions */
  LAN8742_RegisterBusIO(&LAN8742, &LAN8742_IOCtx);

  ETH_CP(0xB3);
  /* Initialize the LAN8742 ETH PHY */
  int32_t phyRes = LAN8742_Init(&LAN8742);
  DIAG_PHY_INIT_RES = (uint32_t)phyRes;
  if (phyRes != LAN8742_STATUS_OK)
  {
    ETH_CP(0xBF);
    netif_set_link_down(netif);
    netif_set_down(netif);
    return;
  }
  ETH_CP(0xB4);

  if (hal_eth_init_status == HAL_OK)
  {
    ethernet_link_check_state(netif);
  }
  else
  {
    Error_Handler();
  }
#endif
}

static err_t low_level_output(struct netif *netif, struct pbuf *p)
{
  uint32_t i = 0U;
  struct pbuf *q = NULL;
  err_t errval = ERR_OK;
  ETH_BufferTypeDef Txbuffer[ETH_TX_DESC_CNT] = {0};

  memset(Txbuffer, 0, ETH_TX_DESC_CNT * sizeof(ETH_BufferTypeDef));

  for (q = p; q != NULL; q = q->next)
  {
    if (i >= ETH_TX_DESC_CNT)
      return ERR_IF;

    Txbuffer[i].buffer = q->payload;
    Txbuffer[i].len = q->len;

    if (i > 0)
    {
      Txbuffer[i - 1].next = &Txbuffer[i];
    }

    if (q->next == NULL)
    {
      Txbuffer[i].next = NULL;
    }

    i++;
  }

  TxConfig.Length = p->tot_len;
  TxConfig.TxBuffer = Txbuffer;
  TxConfig.pData = p;

  DIAG_TX_CALLS++;
  DIAG_TX_LAST_LEN = p->tot_len;
  DIAG_GSTATE = heth.gState;

  /* Flush D-Cache for Tx buffer data so DMA reads correct content */
  for (q = p; q != NULL; q = q->next)
  {
    SCB_CleanDCache_by_Addr((uint32_t *)((uint32_t)q->payload & ~31U),
                            q->len + 32);
  }

  HAL_StatusTypeDef txres = HAL_ETH_Transmit(&heth, &TxConfig, ETH_DMA_TRANSMIT_TIMEOUT);
  DIAG_TX_LAST_RES = (uint32_t)txres;
  if (txres != HAL_OK)
  {
    printf("[ETH] TX FAIL: hal=%d gState=%lu\r\n",
           (int)txres, (unsigned long)heth.gState);
    errval = ERR_IF;
  }

  return errval;
}

static struct pbuf * low_level_input(struct netif *netif)
{
  struct pbuf *p = NULL;

  if (RxAllocStatus == RX_ALLOC_OK)
  {
    HAL_ETH_ReadData(&heth, (void **)&p);
  }
  else
  {
    DIAG_RX_ALLOC_ERR++;
  }

  return p;
}

void ethernetif_input(struct netif *netif)
{
  struct pbuf *p = NULL;
  int maxReads = 10;

  DIAG_RX_CALLS++;

  do
  {
    p = low_level_input(netif);
    if (p != NULL)
    {
      DIAG_RX_PACKETS++;
      if (netif->input(p, netif) != ERR_OK)
      {
        pbuf_free(p);
      }
    }
    maxReads--;
  } while (p != NULL && maxReads > 0);
}

err_t ethernetif_init(struct netif *netif)
{
  LWIP_ASSERT("netif != NULL", (netif != NULL));

#if LWIP_NETIF_HOSTNAME
  netif->hostname = "secureota";
#endif

  netif->name[0] = IFNAME0;
  netif->name[1] = IFNAME1;

#if LWIP_IPV4
#if LWIP_ARP
  netif->output = etharp_output;
#endif
#endif

  netif->linkoutput = low_level_output;

  low_level_init(netif);

  return ERR_OK;
}

void pbuf_free_custom(struct pbuf *p)
{
  struct pbuf_custom *custom_pbuf = (struct pbuf_custom *)p;
  LWIP_MEMPOOL_FREE(RX_POOL, custom_pbuf);

  if (RxAllocStatus == RX_ALLOC_ERROR)
  {
    RxAllocStatus = RX_ALLOC_OK;
  }
}

u32_t sys_now(void)
{
  return HAL_GetTick();
}

/*******************************************************************************
                       ETH MSP Functions
*******************************************************************************/
void HAL_ETH_MspInit(ETH_HandleTypeDef *ethHandle)
{
  GPIO_InitTypeDef GPIO_InitStruct = {0};
  RCC_PeriphCLKInitTypeDef PeriphClkInit = {0};

  if (ethHandle->Instance == ETH)
  {
    PeriphClkInit.PeriphClockSelection = RCC_PERIPHCLK_ETH1REF | RCC_PERIPHCLK_ETH1PHY;
    PeriphClkInit.Eth1RefClockSelection = RCC_ETH1REFCLKSOURCE_PHY;
    PeriphClkInit.Eth1PhyClockSelection = RCC_ETH1PHYCLKSOURCE_PLL3S;
    if (HAL_RCCEx_PeriphCLKConfig(&PeriphClkInit) != HAL_OK)
    {
      Error_Handler();
    }

    __HAL_RCC_ETH1MAC_CLK_ENABLE();
    __HAL_RCC_ETH1TX_CLK_ENABLE();
    __HAL_RCC_ETH1RX_CLK_ENABLE();

    /* Enable AHB SRAM1 clock — DMA descriptors and RX pool live there */
    __HAL_RCC_SRAM1_CLK_ENABLE();

    __HAL_RCC_GPIOD_CLK_ENABLE();
    __HAL_RCC_GPIOB_CLK_ENABLE();
    __HAL_RCC_GPIOG_CLK_ENABLE();
    __HAL_RCC_GPIOA_CLK_ENABLE();

    /**ETH GPIO Configuration (RMII mode)
    PD4  -> ETH_PHY_INTN       PB6  -> ETH_RMII_REF_CLK
    PG12 -> ETH_RMII_TXD1      PG11 -> ETH_RMII_TX_EN
    PG13 -> ETH_RMII_TXD0      PA2  -> ETH_MDIO
    PA7  -> ETH_RMII_CRS_DV    PG6  -> ETH_MDC
    PG4  -> ETH_RMII_RXD0      PG5  -> ETH_RMII_RXD1
    */
    GPIO_InitStruct.Pin = GPIO_PIN_4;
    GPIO_InitStruct.Mode = GPIO_MODE_AF_PP;
    GPIO_InitStruct.Pull = GPIO_NOPULL;
    GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_HIGH;
    GPIO_InitStruct.Alternate = GPIO_AF11_ETH;
    HAL_GPIO_Init(GPIOD, &GPIO_InitStruct);

    GPIO_InitStruct.Pin = GPIO_PIN_6;
    HAL_GPIO_Init(GPIOB, &GPIO_InitStruct);

    GPIO_InitStruct.Pin = GPIO_PIN_12 | GPIO_PIN_11 | GPIO_PIN_13 | GPIO_PIN_6
                          | GPIO_PIN_4 | GPIO_PIN_5;
    HAL_GPIO_Init(GPIOG, &GPIO_InitStruct);

    GPIO_InitStruct.Pin = GPIO_PIN_2 | GPIO_PIN_7;
    HAL_GPIO_Init(GPIOA, &GPIO_InitStruct);
  }
}

void HAL_ETH_MspDeInit(ETH_HandleTypeDef *ethHandle)
{
  if (ethHandle->Instance == ETH)
  {
    __HAL_RCC_ETH1MAC_CLK_DISABLE();
    __HAL_RCC_ETH1TX_CLK_DISABLE();
    __HAL_RCC_ETH1RX_CLK_DISABLE();

    HAL_GPIO_DeInit(GPIOD, GPIO_PIN_4);
    HAL_GPIO_DeInit(GPIOB, GPIO_PIN_6);
    HAL_GPIO_DeInit(GPIOG, GPIO_PIN_12 | GPIO_PIN_11 | GPIO_PIN_13 | GPIO_PIN_6
                          | GPIO_PIN_4 | GPIO_PIN_5);
    HAL_GPIO_DeInit(GPIOA, GPIO_PIN_2 | GPIO_PIN_7);
  }
}

/*******************************************************************************
                       PHY IO Functions
*******************************************************************************/
int32_t ETH_PHY_IO_Init(void)
{
  HAL_ETH_SetMDIOClockRange(&heth);
  return 0;
}

int32_t ETH_PHY_IO_DeInit(void)
{
  return 0;
}

int32_t ETH_PHY_IO_ReadReg(uint32_t DevAddr, uint32_t RegAddr, uint32_t *pRegVal)
{
  if (HAL_ETH_ReadPHYRegister(&heth, DevAddr, RegAddr, pRegVal) != HAL_OK)
  {
    return -1;
  }
  return 0;
}

int32_t ETH_PHY_IO_WriteReg(uint32_t DevAddr, uint32_t RegAddr, uint32_t RegVal)
{
  if (HAL_ETH_WritePHYRegister(&heth, DevAddr, RegAddr, RegVal) != HAL_OK)
  {
    return -1;
  }
  return 0;
}

int32_t ETH_PHY_IO_GetTick(void)
{
  return HAL_GetTick();
}

/**
  * @brief  Check ETH link state and update driver/netif
  */
void ethernet_link_check_state(struct netif *netif)
{
  ETH_MACConfigTypeDef MACConf = {0};
  int32_t PHYLinkState = 0;
  uint32_t linkchanged = 0U, speed = 0U, duplex = 0U;

  PHYLinkState = LAN8742_GetLinkState(&LAN8742);
  DIAG_PHY_LINK = (uint32_t)PHYLinkState;
  DIAG_NETIF_FLAGS = netif->flags;

  if (netif_is_link_up(netif) && (PHYLinkState <= LAN8742_STATUS_LINK_DOWN))
  {
    HAL_ETH_Stop(&heth);
    netif_set_down(netif);
    netif_set_link_down(netif);
  }
  else if (!netif_is_link_up(netif) && (PHYLinkState > LAN8742_STATUS_LINK_DOWN))
  {
    switch (PHYLinkState)
    {
    case LAN8742_STATUS_100MBITS_FULLDUPLEX:
      duplex = ETH_FULLDUPLEX_MODE;
      speed = ETH_SPEED_100M;
      linkchanged = 1;
      break;
    case LAN8742_STATUS_100MBITS_HALFDUPLEX:
      duplex = ETH_HALFDUPLEX_MODE;
      speed = ETH_SPEED_100M;
      linkchanged = 1;
      break;
    case LAN8742_STATUS_10MBITS_FULLDUPLEX:
      duplex = ETH_FULLDUPLEX_MODE;
      speed = ETH_SPEED_10M;
      linkchanged = 1;
      break;
    case LAN8742_STATUS_10MBITS_HALFDUPLEX:
      duplex = ETH_HALFDUPLEX_MODE;
      speed = ETH_SPEED_10M;
      linkchanged = 1;
      break;
    default:
      break;
    }

    if (linkchanged)
    {
      HAL_ETH_GetMACConfig(&heth, &MACConf);
      MACConf.DuplexMode = duplex;
      MACConf.Speed = speed;
      HAL_ETH_SetMACConfig(&heth, &MACConf);
      HAL_StatusTypeDef startRes = HAL_ETH_Start(&heth);
      DIAG_START_RES = (uint32_t)startRes;
      DIAG_GSTATE = heth.gState;
      DIAG_LINK_CHANGED++;
      printf("[ETH] Link UP %luM %s, Start=%d gState=%lu\r\n",
             speed == ETH_SPEED_100M ? 100UL : 10UL,
             duplex == ETH_FULLDUPLEX_MODE ? "FD" : "HD",
             (int)startRes, (unsigned long)heth.gState);
      netif_set_up(netif);
      netif_set_link_up(netif);
    }
  }
}

/*******************************************************************************
                       ETH HAL Callbacks (zero-copy)
*******************************************************************************/
void HAL_ETH_RxAllocateCallback(uint8_t **buff)
{
  struct pbuf_custom *p = LWIP_MEMPOOL_ALLOC(RX_POOL);
  if (p)
  {
    *buff = (uint8_t *)p + offsetof(RxBuff_t, buff);
    p->custom_free_function = pbuf_free_custom;
    pbuf_alloced_custom(PBUF_RAW, 0, PBUF_REF, p, *buff, ETH_RX_BUFFER_SIZE);
  }
  else
  {
    RxAllocStatus = RX_ALLOC_ERROR;
    *buff = NULL;
  }
}

void HAL_ETH_RxLinkCallback(void **pStart, void **pEnd, uint8_t *buff, uint16_t Length)
{
  struct pbuf **ppStart = (struct pbuf **)pStart;
  struct pbuf **ppEnd = (struct pbuf **)pEnd;
  struct pbuf *p = NULL;

  p = (struct pbuf *)(buff - offsetof(RxBuff_t, buff));
  p->next = NULL;
  p->tot_len = 0;
  p->len = Length;

  if (!*ppStart)
  {
    *ppStart = p;
  }
  else
  {
    (*ppEnd)->next = p;
  }
  *ppEnd = p;

  for (p = *ppStart; p != NULL; p = p->next)
  {
    p->tot_len += Length;
  }

  SCB_InvalidateDCache_by_Addr((uint32_t *)buff, Length);
}

void HAL_ETH_TxFreeCallback(uint32_t *buff)
{
  pbuf_free((struct pbuf *)buff);
}
