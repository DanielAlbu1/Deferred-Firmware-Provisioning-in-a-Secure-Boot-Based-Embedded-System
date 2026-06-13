/**
  ******************************************************************************
  * @file    stm32h7rsxx_hal_msp.c
  * @brief   HAL MSP Initialization for Secure OTA Application
  ******************************************************************************
  */

#include "main.h"

void HAL_MspInit(void)
{
}

/**
  * @brief UART MSP Initialization (USART3: PD8=TX, PD9=RX)
  */
void HAL_UART_MspInit(UART_HandleTypeDef *huart)
{
  GPIO_InitTypeDef GPIO_InitStruct = {0};
  RCC_PeriphCLKInitTypeDef PeriphClkInit = {0};

  if (huart->Instance == USART3)
  {
    PeriphClkInit.PeriphClockSelection = RCC_PERIPHCLK_USART234578;
    PeriphClkInit.Usart234578ClockSelection = RCC_USART234578CLKSOURCE_PCLK1;
    if (HAL_RCCEx_PeriphCLKConfig(&PeriphClkInit) != HAL_OK)
    {
      Error_Handler();
    }

    __HAL_RCC_USART3_CLK_ENABLE();
    __HAL_RCC_GPIOD_CLK_ENABLE();

    GPIO_InitStruct.Pin = GPIO_PIN_8 | GPIO_PIN_9;
    GPIO_InitStruct.Mode = GPIO_MODE_AF_PP;
    GPIO_InitStruct.Pull = GPIO_PULLUP;
    GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_HIGH;
    GPIO_InitStruct.Alternate = GPIO_AF7_USART3;
    HAL_GPIO_Init(GPIOD, &GPIO_InitStruct);
  }
}

void HAL_UART_MspDeInit(UART_HandleTypeDef *huart)
{
  if (huart->Instance == USART3)
  {
    __HAL_RCC_USART3_CLK_DISABLE();
    HAL_GPIO_DeInit(GPIOD, GPIO_PIN_8 | GPIO_PIN_9);
  }
}

/**
  * @brief XSPI MSP Initialization (GPIO + clocks for external flash on XSPIM Port 2)
  *        Matches BSP XSPI_NOR_MspInit pattern for reliability.
  */
void HAL_XSPI_MspInit(XSPI_HandleTypeDef *hxspi)
{
  GPIO_InitTypeDef GPIO_InitStruct = {0};
  RCC_PeriphCLKInitTypeDef PeriphClkInit = {0};

  UNUSED(hxspi);

  /* Enable XSPIM2 power supply — REQUIRED for Port 2 IO to reach the flash */
  HAL_PWREx_EnableXSPIM2();

  /* HSLV for high-speed IO (BSP does this right after PWR enable) */
  HAL_SBS_EnableIOSpeedOptimize(SBS_IO_XSPI2_HSLV);

  /* Enable GPION clock for flash pins */
  __HAL_RCC_GPION_CLK_ENABLE();

  /* XSPI2 clock from PLL2S (200MHz) for reliable flash access */
  PeriphClkInit.PeriphClockSelection = RCC_PERIPHCLK_XSPI2;
  PeriphClkInit.Xspi2ClockSelection = RCC_XSPI2CLKSOURCE_PLL2S;
  if (HAL_RCCEx_PeriphCLKConfig(&PeriphClkInit) != HAL_OK)
  {
    Error_Handler();
  }

  __HAL_RCC_XSPI2_CLK_ENABLE();

  /* Hardware reset XSPI2 peripheral — ensures clean state */
  __HAL_RCC_XSPI2_FORCE_RESET();
  __HAL_RCC_XSPI2_RELEASE_RESET();

  /* CS pin with pull-up (BSP pattern) */
  GPIO_InitStruct.Pin       = GPIO_PIN_1;
  GPIO_InitStruct.Mode      = GPIO_MODE_AF_PP;
  GPIO_InitStruct.Speed     = GPIO_SPEED_FREQ_VERY_HIGH;
  GPIO_InitStruct.Pull      = GPIO_PULLUP;
  GPIO_InitStruct.Alternate = GPIO_AF9_XSPIM_P2;
  HAL_GPIO_Init(GPION, &GPIO_InitStruct);

  /* CLK pin — no pull */
  GPIO_InitStruct.Pin       = GPIO_PIN_6;
  GPIO_InitStruct.Pull      = GPIO_NOPULL;
  HAL_GPIO_Init(GPION, &GPIO_InitStruct);

  /* DQS, D0-D7 pins — no pull */
  GPIO_InitStruct.Pin       = GPIO_PIN_0 | GPIO_PIN_2 | GPIO_PIN_3 |
                              GPIO_PIN_4 | GPIO_PIN_5 | GPIO_PIN_8 |
                              GPIO_PIN_9 | GPIO_PIN_10 | GPIO_PIN_11;
  HAL_GPIO_Init(GPION, &GPIO_InitStruct);
}
