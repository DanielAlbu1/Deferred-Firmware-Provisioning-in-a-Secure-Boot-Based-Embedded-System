/**
  ******************************************************************************
  * @file    system_stm32h7rsxx.c
  * @brief   CMSIS Cortex-M7 Device Peripheral Access Layer System Source File
  ******************************************************************************
  */

#include "stm32h7rsxx.h"
#include <math.h>

#if !defined (HSE_VALUE)
  #define HSE_VALUE    24000000UL
#endif
#if !defined (HSI_VALUE)
  #define HSI_VALUE    64000000UL
#endif
#if !defined (CSI_VALUE)
  #define CSI_VALUE    4000000UL
#endif

#if defined(__ICCARM__)
extern uint32_t __vector_table;
#define INTVECT_START ((uint32_t)& __vector_table)
#elif defined(__CC_ARM) || defined(__ARMCC_VERSION)
extern void * __Vectors;
#define INTVECT_START ((uint32_t) & __Vectors)
#elif defined(__GNUC__)
extern void * g_pfnVectors;
#define INTVECT_START ((uint32_t)& g_pfnVectors)
#endif

uint32_t SystemCoreClock = HSI_VALUE;

void SystemInit(void)
{
  /* Debug checkpoint — survives IWDG reset, readable via SWD */
  (*(volatile uint32_t *)0x2402FF40) = 0x01;

  SCB->VTOR = INTVECT_START;

  (*(volatile uint32_t *)0x2402FF40) = 0x02;

#if (__FPU_PRESENT == 1) && (__FPU_USED == 1)
  SCB->CPACR |= ((3UL << 20U) | (3UL << 22U));
#endif

  (*(volatile uint32_t *)0x2402FF40) = 0x03;
}

void SystemCoreClockUpdate(void)
{
  uint32_t sysclk, hsivalue, pllsource, pllm, pllp, core_presc;
  float_t pllfracn, pllvco;

  switch (RCC->CFGR & RCC_CFGR_SWS)
  {
  case 0x00:
    sysclk = (HSI_VALUE >> ((RCC->CR & RCC_CR_HSIDIV) >> RCC_CR_HSIDIV_Pos));
    break;
  case 0x08:
    sysclk = CSI_VALUE;
    break;
  case 0x10:
    sysclk = HSE_VALUE;
    break;
  case 0x18:
    pllsource = (RCC->PLLCKSELR & RCC_PLLCKSELR_PLLSRC);
    pllm = ((RCC->PLLCKSELR & RCC_PLLCKSELR_DIVM1) >> RCC_PLLCKSELR_DIVM1_Pos);
    if ((RCC->PLLCFGR & RCC_PLLCFGR_PLL1FRACEN) != 0U)
    {
      pllfracn = (float_t)(uint32_t)(((RCC->PLL1FRACR & RCC_PLL1FRACR_FRACN) >> RCC_PLL1FRACR_FRACN_Pos));
    }
    else
    {
      pllfracn = (float_t)0U;
    }
    if (pllm != 0U)
    {
      switch (pllsource)
      {
      case 0x02:
        pllvco = ((float_t)HSE_VALUE / (float_t)pllm) * ((float_t)(uint32_t)(RCC->PLL1DIVR1 & RCC_PLL1DIVR1_DIVN) + (pllfracn / (float_t)0x2000) + (float_t)1);
        break;
      case 0x01:
        pllvco = ((float_t)CSI_VALUE / (float_t)pllm) * ((float_t)(uint32_t)(RCC->PLL1DIVR1 & RCC_PLL1DIVR1_DIVN) + (pllfracn / (float_t)0x2000) + (float_t)1);
        break;
      case 0x00:
      default:
        hsivalue = (HSI_VALUE >> ((RCC->CR & RCC_CR_HSIDIV) >> RCC_CR_HSIDIV_Pos));
        pllvco = ((float_t)hsivalue / (float_t)pllm) * ((float_t)(uint32_t)(RCC->PLL1DIVR1 & RCC_PLL1DIVR1_DIVN) + (pllfracn / (float_t)0x2000) + (float_t)1);
        break;
      }
      pllp = (((RCC->PLL1DIVR1 & RCC_PLL1DIVR1_DIVP) >> RCC_PLL1DIVR1_DIVP_Pos) + 1U);
      sysclk = (uint32_t)(float_t)(pllvco / (float_t)pllp);
    }
    else
    {
      sysclk = 0U;
    }
    break;
  default:
    sysclk = (HSI_VALUE >> ((RCC->CR & RCC_CR_HSIDIV) >> RCC_CR_HSIDIV_Pos));
    break;
  }

  core_presc = (RCC->CDCFGR & RCC_CDCFGR_CPRE);
  if (core_presc >= 8U)
  {
    SystemCoreClock = (sysclk >> (core_presc - RCC_CDCFGR_CPRE_3 + 1U));
  }
  else
  {
    SystemCoreClock = sysclk;
  }
}
