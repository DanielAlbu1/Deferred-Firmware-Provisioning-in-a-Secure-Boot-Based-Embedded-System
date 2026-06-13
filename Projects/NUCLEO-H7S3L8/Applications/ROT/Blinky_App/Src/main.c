/**
  * @file    main.c
  * @brief   Blinky deployment firmware - proof that OTA succeeded
  *          Blinks LD1 (green, PD10) + LD2 (yellow, PD13) + LD3 (red, PB7)
  *          and prints status on UART3 (ST-Link VCP).
  */
#include "stm32h7rsxx_hal.h"
#include <stdio.h>

#define FW_VERSION_STR "2.0.0"

/* LED pins */
#define LED_GREEN_Pin      GPIO_PIN_10
#define LED_GREEN_Port     GPIOD
#define LED_YELLOW_Pin     GPIO_PIN_13
#define LED_YELLOW_Port    GPIOD
#define LED_RED_Pin        GPIO_PIN_7
#define LED_RED_Port       GPIOB

UART_HandleTypeDef huart3;

/* Forward declarations */
static void SystemClock_Config(void);
static void MX_GPIO_Init(void);
static void MX_USART3_UART_Init(void);
static void MPU_Config(void);

/* printf redirect */
int __io_putchar(int ch)
{
  HAL_UART_Transmit(&huart3, (uint8_t *)&ch, 1, HAL_MAX_DELAY);
  return ch;
}

/* SysTick interrupt handler — required for HAL_Delay */
void SysTick_Handler(void)
{
  HAL_IncTick();
}

int main(void)
{
  (*(volatile uint32_t *)0x2402FF40) = 0xA0;
  __enable_irq();

  (*(volatile uint32_t *)0x2402FF40) = 0xA1;

  /* HAL_Init configures SysTick — needed for HAL_Delay */
  HAL_Init();

  (*(volatile uint32_t *)0x2402FF40) = 0xA2;

  /* GPIO init - enable clocks and configure pins */
  __HAL_RCC_GPIOD_CLK_ENABLE();
  __HAL_RCC_GPIOB_CLK_ENABLE();

  GPIO_InitTypeDef GPIO_InitStruct = {0};
  GPIO_InitStruct.Pin = LED_GREEN_Pin | LED_YELLOW_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOD, &GPIO_InitStruct);

  GPIO_InitStruct.Pin = LED_RED_Pin;
  HAL_GPIO_Init(GPIOB, &GPIO_InitStruct);

  (*(volatile uint32_t *)0x2402FF40) = 0xA3;

  /* UART3 init for VCP */
  MX_USART3_UART_Init();

  (*(volatile uint32_t *)0x2402FF40) = 0xA4;

  printf("\r\n");
  printf("*********************************************\r\n");
  printf("*  BLINKY - Deployment Firmware v%s     *\r\n", FW_VERSION_STR);
  printf("*  OTA Provisioning SUCCESSFUL!             *\r\n");
  printf("*  NUCLEO-H7S3L8 | Dissertation Demo        *\r\n");
  printf("*********************************************\r\n");
  printf("\r\n");

  (*(volatile uint32_t *)0x2402FF40) = 0xA5;

  /* Blink loop */
  uint32_t count = 0;
  while (1)
  {
    switch (count % 3)
    {
      case 0:
        GPIOD->BSRR = LED_GREEN_Pin;
        GPIOD->BSRR = (uint32_t)LED_YELLOW_Pin << 16;
        GPIOB->BSRR = (uint32_t)LED_RED_Pin << 16;
        break;
      case 1:
        GPIOD->BSRR = (uint32_t)LED_GREEN_Pin << 16;
        GPIOD->BSRR = LED_YELLOW_Pin;
        GPIOB->BSRR = (uint32_t)LED_RED_Pin << 16;
        break;
      case 2:
        GPIOD->BSRR = (uint32_t)LED_GREEN_Pin << 16;
        GPIOD->BSRR = (uint32_t)LED_YELLOW_Pin << 16;
        GPIOB->BSRR = LED_RED_Pin;
        break;
    }

    if ((count % 10) == 0)
    {
      printf("[BLINKY] Running... tick=%lu\r\n", (unsigned long)HAL_GetTick());
    }

    HAL_Delay(300);
    count++;
  }
}

/* -------- System Clock (HSI only, same as SecureOTA_App) -------- */
static void SystemClock_Config(void)
{
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};

  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSI;
  RCC_OscInitStruct.HSIState = RCC_HSI_ON;
  RCC_OscInitStruct.HSIDiv = RCC_HSI_DIV1;
  RCC_OscInitStruct.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
  RCC_OscInitStruct.PLL1.PLLState = RCC_PLL_NONE;

  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    /* If clock config fails, just continue with default clocks */
  }
}

/* -------- GPIO Init (LEDs) -------- */
static void MX_GPIO_Init(void)
{
  GPIO_InitTypeDef GPIO_InitStruct = {0};

  __HAL_RCC_GPIOD_CLK_ENABLE();
  __HAL_RCC_GPIOB_CLK_ENABLE();

  /* LD1 (PD10) + LD2 (PD13) */
  HAL_GPIO_WritePin(GPIOD, LED_GREEN_Pin | LED_YELLOW_Pin, GPIO_PIN_RESET);
  GPIO_InitStruct.Pin = LED_GREEN_Pin | LED_YELLOW_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOD, &GPIO_InitStruct);

  /* LD3 (PB7) */
  HAL_GPIO_WritePin(GPIOB, LED_RED_Pin, GPIO_PIN_RESET);
  GPIO_InitStruct.Pin = LED_RED_Pin;
  HAL_GPIO_Init(GPIOB, &GPIO_InitStruct);
}

/* -------- USART3 (ST-Link VCP, PD8/PD9) -------- */
static void MX_USART3_UART_Init(void)
{
  __HAL_RCC_USART3_CLK_ENABLE();
  __HAL_RCC_GPIOD_CLK_ENABLE();

  GPIO_InitTypeDef GPIO_InitStruct = {0};
  GPIO_InitStruct.Pin = GPIO_PIN_8 | GPIO_PIN_9;
  GPIO_InitStruct.Mode = GPIO_MODE_AF_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_HIGH;
  GPIO_InitStruct.Alternate = GPIO_AF7_USART3;
  HAL_GPIO_Init(GPIOD, &GPIO_InitStruct);

  huart3.Instance = USART3;
  huart3.Init.BaudRate = 115200;
  huart3.Init.WordLength = UART_WORDLENGTH_8B;
  huart3.Init.StopBits = UART_STOPBITS_1;
  huart3.Init.Parity = UART_PARITY_NONE;
  huart3.Init.Mode = UART_MODE_TX_RX;
  huart3.Init.HwFlowCtl = UART_HWCONTROL_NONE;
  huart3.Init.OverSampling = UART_OVERSAMPLING_16;
  HAL_UART_Init(&huart3);
}

/* -------- MPU Config -------- */
static void MPU_Config(void)
{
  HAL_MPU_Disable();
  /* PRIVDEFENA: default privileged access to all memory. 
     No specific regions needed for blinky (no DMA). */
  HAL_MPU_Enable(MPU_PRIVILEGED_DEFAULT);
}
