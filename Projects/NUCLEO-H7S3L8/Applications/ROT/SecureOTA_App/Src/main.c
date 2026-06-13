/**
  ******************************************************************************
  * @file    main.c
  * @author  Dissertation Project
  * @brief   Secure OTA Firmware Update Application - NUCLEO-H7S3L8
  *
  *          Based on STM32 LwIP HTTP Server Netconn RTOS example structure.
  *          Bare-metal (NO_SYS=1) with LwIP polling.
  *
  *          Boot flow:
  *          STiROT -> STiROT_iLoader -> OEMuROT -> SecureOTA_App (this)
  *
  *          For standalone test: direct boot from internal flash at 0x08000000.
  ******************************************************************************
  */

#include "main.h"
#include "lwip.h"
#include "ota_update.h"
#include <stdio.h>
#include <string.h>
#include "crypto_verify.h"

UART_HandleTypeDef huart3;
XSPI_HandleTypeDef hxspi1;

extern struct netif gnetif;

/* Private function prototypes */
static void MPU_Config(void);
static void SystemClock_Config(void);
static void MX_GPIO_Init(void);
static void MX_USART3_UART_Init(void);
static void MX_XSPI1_Init(void);

#if defined(__ICCARM__)
size_t __write(int file, unsigned char const *ptr, size_t len)
{
  size_t idx;
  unsigned char const *pdata = ptr;
  for (idx = 0; idx < len; idx++)
  {
    iar_fputc((int)*pdata);
    pdata++;
  }
  return len;
}
int iar_fputc(int ch);
#define PUTCHAR_PROTOTYPE int iar_fputc(int ch)
#elif defined(__CC_ARM) || defined(__ARMCC_VERSION)
#define PUTCHAR_PROTOTYPE int fputc(int ch, FILE *f)
#elif defined(__GNUC__)
#define PUTCHAR_PROTOTYPE int __io_putchar(int ch)
#endif

/**
  * @brief  The application entry point.
  */
/* Write checkpoint to SRAM2 for SWD debugging — survives IWDG reset */
#define APP_CP(n) (*(volatile uint32_t *)0x2402FF40 = (n))

int main(void)
{
  /* Re-enable interrupts — bootloader jumped with __disable_irq() */
  __enable_irq();

  APP_CP(0xA0);

  /* MPU Configuration */
  MPU_Config();
  APP_CP(0xA1);

  /* Enable I-Cache and D-Cache */
  SCB_EnableICache();
  APP_CP(0xA2);
  SCB_EnableDCache();
  APP_CP(0xA3);

  /* Update SystemCoreClock variable according to RCC registers values */
  SystemCoreClockUpdate();
  APP_CP(0xA4);

  /* Reset of all peripherals, Initializes the Flash interface and the Systick */
  HAL_Init();
  APP_CP(0xA5);

  /* Configure system clocks - PLL3 for Ethernet */
  SystemClock_Config();
  APP_CP(0xA6);

  /* Initialize all configured peripherals */
  MX_GPIO_Init();
  APP_CP(0xA7);
  MX_USART3_UART_Init();
  APP_CP(0xA8);

  printf("\r\n");
  printf("=============================================\r\n");
  printf("  Secure Supply Chain Boot - OTA Application\r\n");
  printf("  Firmware version: %s\r\n", FW_VERSION_STR);
  printf("  NUCLEO-H7S3L8 | Dissertation Project\r\n");
  printf("=============================================\r\n");
  printf("State: Ethernet Initialization ...\r\n");
  APP_CP(0xA9);

  /* Initialize crypto engine (HASH peripheral + mbed-crypto) */
  crypto_init();
  APP_CP(0xAA);

  /* Initialize LwIP stack and Ethernet */
  MX_LWIP_Init();
  APP_CP(0xAB);

  /* Initialize XSPI1 for external flash OTA writes */
  *(volatile uint32_t *)0x20000000 = 0xBEEF0001;  /* DTCM bottom: XSPI init start */
  MX_XSPI1_Init();
  *(volatile uint32_t *)0x20000004 = 0xBEEF0002;  /* DTCM bottom: XSPI init done */
  APP_CP(0xAC);

  /* Clear stale secondary slot to prevent bootloader swap loop */
  ota_clear_secondary_header();

  /* Start the OTA TCP server on port 5000 */
  ota_server_init(OTA_SERVER_PORT);
  printf("[OTA]  Server listening on port %d\r\n", OTA_SERVER_PORT);

  /* Green LED ON = application running */
  HAL_GPIO_WritePin(LED_GREEN_GPIO_Port, LED_GREEN_Pin, GPIO_PIN_SET);

  /* Infinite loop - bare-metal LwIP polling */
  static uint32_t xspi_test_cnt = 0;
  while (1)
  {
    /* Process LwIP (ETH input, timers, DHCP, link check) */
    MX_LWIP_Process();

    /* Periodic XSPI health check (every ~1000 iterations) */
    if ((++xspi_test_cnt & 0x3FF) == 0)
    {
      XSPI_RegularCmdTypeDef tcmd = {0};
      uint8_t tid[3] = {0};
      tcmd.OperationType    = HAL_XSPI_OPTYPE_COMMON_CFG;
      tcmd.InstructionMode  = HAL_XSPI_INSTRUCTION_1_LINE;
      tcmd.InstructionWidth = HAL_XSPI_INSTRUCTION_8_BITS;
      tcmd.Instruction      = 0x9F;
      tcmd.AddressMode      = HAL_XSPI_ADDRESS_NONE;
      tcmd.DataMode         = HAL_XSPI_DATA_1_LINE;
      tcmd.DataLength       = 3;
      if (HAL_XSPI_Command(&hxspi1, &tcmd, HAL_XSPI_TIMEOUT_DEFAULT_VALUE) == HAL_OK &&
          HAL_XSPI_Receive(&hxspi1, tid, HAL_XSPI_TIMEOUT_DEFAULT_VALUE) == HAL_OK)
      {
        *(volatile uint32_t *)0x30007F20 = ((uint32_t)tid[0] << 16) |
                                            ((uint32_t)tid[1] << 8) | tid[2];
      }
      else
      {
        *(volatile uint32_t *)0x30007F20 = 0xDEAD0000 | hxspi1.State;
        /* Abort to clear BUSY state so next attempt can proceed */
        HAL_XSPI_Abort(&hxspi1);
      }
      *(volatile uint32_t *)0x30007F24 = xspi_test_cnt;
    }

    /* Check if OTA update was received */
    if (ota_update_pending())
    {
      printf("[OTA]  Firmware received. Installing: secondary -> primary...\r\n");
      HAL_GPIO_WritePin(LED_GREEN_GPIO_Port, LED_GREEN_Pin, GPIO_PIN_RESET);
      HAL_GPIO_WritePin(LED_YELLOW_GPIO_Port, LED_YELLOW_Pin, GPIO_PIN_SET);

      int rc = ota_install_update();
      if (rc != 0)
      {
        printf("[OTA]  Install FAILED (rc=%d). Staying on current firmware.\r\n", rc);
        /* Turn LED red to indicate failure */
        HAL_GPIO_WritePin(LED_YELLOW_GPIO_Port, LED_YELLOW_Pin, GPIO_PIN_RESET);
        HAL_GPIO_WritePin(LED_RED_GPIO_Port, LED_RED_Pin, GPIO_PIN_SET);
      }
      /* ota_install_update reboots on success, so we only get here on failure */
    }
  }
}

/* ============================================================================
   System Clock Configuration
   PLL2 for XSPI external flash: 200 MHz (PLL2S)
   PLL3 for ETH PHY 50 MHz clock (PLL3S)
   Source: HSI (64 MHz) - always available, no external crystal needed.
   ============================================================================ */
static void SystemClock_Config(void)
{
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};

  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSI;
  RCC_OscInitStruct.HSIState = RCC_HSI_ON;
  RCC_OscInitStruct.HSIDiv = RCC_HSI_DIV1;
  RCC_OscInitStruct.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
  RCC_OscInitStruct.PLL1.PLLState = RCC_PLL_NONE;

  /* PLL2: HSI/8*25=200MHz VCO, PLL2S=200MHz for XSPI clock */
  RCC_OscInitStruct.PLL2.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL2.PLLSource = RCC_PLLSOURCE_HSI;
  RCC_OscInitStruct.PLL2.PLLM = 8;
  RCC_OscInitStruct.PLL2.PLLN = 25;
  RCC_OscInitStruct.PLL2.PLLP = 2;
  RCC_OscInitStruct.PLL2.PLLQ = 2;
  RCC_OscInitStruct.PLL2.PLLR = 2;
  RCC_OscInitStruct.PLL2.PLLS = 1;   /* 200/1 = 200 MHz for XSPI */
  RCC_OscInitStruct.PLL2.PLLT = 2;
  RCC_OscInitStruct.PLL2.PLLFractional = 0;

  /* PLL3: HSI/8*25=200MHz VCO, PLL3S=50MHz for ETH */
  RCC_OscInitStruct.PLL3.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL3.PLLSource = RCC_PLLSOURCE_HSI;
  RCC_OscInitStruct.PLL3.PLLM = 8;
  RCC_OscInitStruct.PLL3.PLLN = 25;
  RCC_OscInitStruct.PLL3.PLLP = 2;
  RCC_OscInitStruct.PLL3.PLLQ = 2;
  RCC_OscInitStruct.PLL3.PLLR = 2;
  RCC_OscInitStruct.PLL3.PLLS = 4;   /* 200/4 = 50 MHz for ETH */
  RCC_OscInitStruct.PLL3.PLLT = 2;
  RCC_OscInitStruct.PLL3.PLLFractional = 0;

  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }
}

/* ============================================================================
   USART3 Initialization (PD8=TX, PD9=RX, 115200 baud)
   ============================================================================ */
static void MX_USART3_UART_Init(void)
{
  huart3.Instance = USART3;
  huart3.Init.BaudRate = 115200;
  huart3.Init.WordLength = UART_WORDLENGTH_8B;
  huart3.Init.StopBits = UART_STOPBITS_1;
  huart3.Init.Parity = UART_PARITY_NONE;
  huart3.Init.Mode = UART_MODE_TX_RX;
  huart3.Init.HwFlowCtl = UART_HWCONTROL_NONE;
  huart3.Init.OverSampling = UART_OVERSAMPLING_16;
  huart3.Init.OneBitSampling = UART_ONE_BIT_SAMPLE_DISABLE;
  huart3.Init.ClockPrescaler = UART_PRESCALER_DIV1;
  huart3.AdvancedInit.AdvFeatureInit = UART_ADVFEATURE_NO_INIT;
  if (HAL_UART_Init(&huart3) != HAL_OK)
  {
    Error_Handler();
  }
  if (HAL_UARTEx_SetTxFifoThreshold(&huart3, UART_TXFIFO_THRESHOLD_1_8) != HAL_OK)
  {
    Error_Handler();
  }
  if (HAL_UARTEx_SetRxFifoThreshold(&huart3, UART_RXFIFO_THRESHOLD_1_8) != HAL_OK)
  {
    Error_Handler();
  }
  if (HAL_UARTEx_DisableFifoMode(&huart3) != HAL_OK)
  {
    Error_Handler();
  }
}

/* ============================================================================
   GPIO Initialization - LEDs (matches STM32 LwIP example)
   ============================================================================ */
static void MX_GPIO_Init(void)
{
  GPIO_InitTypeDef GPIO_InitStruct = {0};

  /* SBS clock enable - REQUIRED on H7RS for GPIO alternate functions */
  __HAL_RCC_SBS_CLK_ENABLE();

  /* GPIO Ports Clock Enable */
  __HAL_RCC_GPIOD_CLK_ENABLE();
  __HAL_RCC_GPIOB_CLK_ENABLE();
  __HAL_RCC_GPIOG_CLK_ENABLE();
  __HAL_RCC_GPIOA_CLK_ENABLE();

  /* Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(LED_RED_GPIO_Port, LED_RED_Pin, GPIO_PIN_RESET);
  HAL_GPIO_WritePin(GPIOD, LED_YELLOW_Pin | LED_GREEN_Pin, GPIO_PIN_RESET);

  /* LED_RED (PB7) */
  GPIO_InitStruct.Pin = LED_RED_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_PULLUP;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_HIGH;
  HAL_GPIO_Init(LED_RED_GPIO_Port, &GPIO_InitStruct);

  /* LED_YELLOW (PD13) and LED_GREEN (PD10) */
  GPIO_InitStruct.Pin = LED_YELLOW_Pin | LED_GREEN_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_PULLUP;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
  HAL_GPIO_Init(GPIOD, &GPIO_InitStruct);
}

/* ============================================================================
   Printf retarget to USART3
   ============================================================================ */
PUTCHAR_PROTOTYPE
{
  HAL_UART_Transmit(&huart3, (uint8_t *)&ch, 1, 0xFFFF);
  return ch;
}

/* ============================================================================
   MPU Configuration for LoadAndRun mode (code in SRAM3 @ 0x24040400)
   Only ETH DMA area needs special MPU attributes (non-cacheable).
   Everything else uses default privileged access (PRIVDEFENA).
   ============================================================================ */
static void MPU_Config(void)
{
  MPU_Region_InitTypeDef MPU_InitStruct = {0};

  HAL_MPU_Disable();

  /* Region 0: AHB SRAM (0x30000000, 32KB) — Non-cacheable for ETH DMA
     ETH DMA descriptors (RX+TX) and RX buffer pool live here per linker script.
     Must be non-cacheable so CPU and ETH DMA see coherent data. */
  MPU_InitStruct.Enable           = MPU_REGION_ENABLE;
  MPU_InitStruct.Number           = MPU_REGION_NUMBER0;
  MPU_InitStruct.BaseAddress      = 0x30000000;
  MPU_InitStruct.Size             = MPU_REGION_SIZE_32KB;
  MPU_InitStruct.SubRegionDisable = 0x0;
  MPU_InitStruct.TypeExtField     = MPU_TEX_LEVEL1;
  MPU_InitStruct.AccessPermission = MPU_REGION_FULL_ACCESS;
  MPU_InitStruct.DisableExec      = MPU_INSTRUCTION_ACCESS_DISABLE;
  MPU_InitStruct.IsShareable      = MPU_ACCESS_SHAREABLE;
  MPU_InitStruct.IsCacheable      = MPU_ACCESS_NOT_CACHEABLE;
  MPU_InitStruct.IsBufferable     = MPU_ACCESS_NOT_BUFFERABLE;
  HAL_MPU_ConfigRegion(&MPU_InitStruct);

  /* PRIVDEFENA: all regions not covered by an MPU region get default
     privileged access. No background deny — XSPI, peripherals, SRAM all OK. */
  HAL_MPU_Enable(MPU_PRIVILEGED_DEFAULT);
}

/* ============================================================================
   XSPI Init for external flash (MX25UW25645GXD — xSPI variant)
   JEDEC ID: C2 81 39 (xSPI) — different from standard MX25UW25645G (C2 25 39)
   Bootloader leaves flash in OPI DTR. MACRONIX/DHQC reset puts it back to SPI.
   XSPI2 natively maps to Port 2 — no XSPIM routing needed.
   ============================================================================ */
static void MX_XSPI1_Init(void)
{
  XSPI_RegularCmdTypeDef cmd = {0};
  uint8_t spi_id[3] = {0};
  HAL_StatusTypeDef rc;

  /* ---- Clear XSPIM: bootloader left XSPI1 on Port2 causing mux ---- */
  __HAL_RCC_XSPIM_CLK_ENABLE();
  XSPIM->CR = 0;

  /* ---- Kill XSPI1: bootloader left it active on Port2, reset + disable ---- */
  __HAL_RCC_XSPI1_CLK_ENABLE();
  __HAL_RCC_XSPI1_FORCE_RESET();
  __HAL_RCC_XSPI1_RELEASE_RESET();
  __HAL_RCC_XSPI1_CLK_DISABLE();

  /* ================================================================
     PHASE 1: Init in MACRONIX/DTR mode to send OPI-DTR reset
     (flash is in OPI DTR from bootloader — needs DHQC timing)
     ================================================================ */
  hxspi1.Instance = XSPI2;
  hxspi1.Init.FifoThresholdByte       = 4;
  hxspi1.Init.MemoryMode              = HAL_XSPI_SINGLE_MEM;
  hxspi1.Init.MemoryType              = HAL_XSPI_MEMTYPE_MACRONIX;
  hxspi1.Init.MemorySize              = HAL_XSPI_SIZE_256MB;
  hxspi1.Init.ChipSelectHighTimeCycle = 2;
  hxspi1.Init.FreeRunningClock        = HAL_XSPI_FREERUNCLK_DISABLE;
  hxspi1.Init.ClockMode               = HAL_XSPI_CLOCK_MODE_0;
  hxspi1.Init.WrapSize                = HAL_XSPI_WRAP_NOT_SUPPORTED;
  hxspi1.Init.ClockPrescaler          = 3;   /* 200/(3+1) = 50 MHz */
  hxspi1.Init.SampleShifting          = HAL_XSPI_SAMPLE_SHIFT_NONE;
  hxspi1.Init.DelayHoldQuarterCycle   = HAL_XSPI_DHQC_ENABLE;
  hxspi1.Init.ChipSelectBoundary      = HAL_XSPI_BONDARYOF_NONE;
  hxspi1.Init.MaxTran                 = 0;
  hxspi1.Init.Refresh                 = 0;
  hxspi1.Init.MemorySelect            = HAL_XSPI_CSSEL_NCS1;

  if (HAL_XSPI_Init(&hxspi1) != HAL_OK)
  {
    printf("[XSPI] init failed\r\n");
    return;
  }

  /* Send OPI-DTR reset (instruction-only, no data, no abort needed) */
  memset(&cmd, 0, sizeof(cmd));
  cmd.OperationType      = HAL_XSPI_OPTYPE_COMMON_CFG;
  cmd.InstructionMode    = HAL_XSPI_INSTRUCTION_8_LINES;
  cmd.InstructionDTRMode = HAL_XSPI_INSTRUCTION_DTR_ENABLE;
  cmd.InstructionWidth   = HAL_XSPI_INSTRUCTION_16_BITS;
  cmd.AddressMode        = HAL_XSPI_ADDRESS_NONE;
  cmd.DataMode           = HAL_XSPI_DATA_NONE;

  cmd.Instruction = 0x6699;  /* Reset Enable */
  HAL_XSPI_Command(&hxspi1, &cmd, 1000);
  cmd.Instruction = 0x9966;  /* Reset Memory */
  HAL_XSPI_Command(&hxspi1, &cmd, 1000);

  /* Also send SPI reset (in case flash wasn't in OPI DTR) */
  memset(&cmd, 0, sizeof(cmd));
  cmd.OperationType    = HAL_XSPI_OPTYPE_COMMON_CFG;
  cmd.InstructionMode  = HAL_XSPI_INSTRUCTION_1_LINE;
  cmd.InstructionWidth = HAL_XSPI_INSTRUCTION_8_BITS;
  cmd.AddressMode      = HAL_XSPI_ADDRESS_NONE;
  cmd.DataMode         = HAL_XSPI_DATA_NONE;
  cmd.Instruction      = 0x66;
  HAL_XSPI_Command(&hxspi1, &cmd, 1000);
  cmd.Instruction      = 0x99;
  HAL_XSPI_Command(&hxspi1, &cmd, 1000);

  HAL_Delay(40);  /* Wait for reset (datasheet: 35us typ) */

  /* ================================================================
     PHASE 2: Reinit in MICRON/STR for standard SPI operations
     ================================================================ */
  HAL_XSPI_DeInit(&hxspi1);
  hxspi1.Init.MemoryType            = HAL_XSPI_MEMTYPE_MICRON;
  hxspi1.Init.DelayHoldQuarterCycle = HAL_XSPI_DHQC_DISABLE;

  if (HAL_XSPI_Init(&hxspi1) != HAL_OK)
  {
    printf("[XSPI] SPI reinit failed\r\n");
    return;
  }

  /* Read JEDEC ID */
  memset(&cmd, 0, sizeof(cmd));
  cmd.OperationType    = HAL_XSPI_OPTYPE_COMMON_CFG;
  cmd.InstructionMode  = HAL_XSPI_INSTRUCTION_1_LINE;
  cmd.InstructionWidth = HAL_XSPI_INSTRUCTION_8_BITS;
  cmd.Instruction      = 0x9F;
  cmd.AddressMode      = HAL_XSPI_ADDRESS_NONE;
  cmd.DataMode         = HAL_XSPI_DATA_1_LINE;
  cmd.DataLength       = 3;
  cmd.DummyCycles      = 0;

  rc = HAL_XSPI_Command(&hxspi1, &cmd, 1000);
  if (rc == HAL_OK)
    rc = HAL_XSPI_Receive(&hxspi1, spi_id, 1000);

  if (rc != HAL_OK)
  {
    printf("[XSPI] JEDEC read failed rc=%d\r\n", rc);
    HAL_XSPI_Abort(&hxspi1);
    return;
  }

  printf("[XSPI] Flash ID: %02X %02X %02X\r\n", spi_id[0], spi_id[1], spi_id[2]);

  /* Accept both standard (C2 25 39) and xSPI variant (C2 81 39) */
  if (spi_id[0] == 0xC2 && (spi_id[1] == 0x25 || spi_id[1] == 0x81) && spi_id[2] == 0x39)
  {
    printf("[XSPI] MX25UW25645G ready in SPI mode\r\n");
  }
  else
  {
    printf("[XSPI] Unknown flash ID!\r\n");
  }
}

/* ============================================================================
   Error Handler
   ============================================================================ */
void Error_Handler(void)
{
  printf("Critical Error\r\n");
  while (1)
  {
    HAL_GPIO_TogglePin(LED_RED_GPIO_Port, LED_RED_Pin);
    HAL_Delay(500);
  }
}

#ifdef USE_FULL_ASSERT
void assert_failed(uint8_t *file, uint32_t line)
{
  while (1)
  {
  }
}
#endif
