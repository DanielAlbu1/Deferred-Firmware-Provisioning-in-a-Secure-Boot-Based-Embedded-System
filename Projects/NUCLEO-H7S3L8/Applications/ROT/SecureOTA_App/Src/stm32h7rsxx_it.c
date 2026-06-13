/**
  ******************************************************************************
  * @file    stm32h7rsxx_it.c
  * @brief   Interrupt Service Routines for Secure OTA Application
  ******************************************************************************
  */

#include "main.h"
#include "stm32h7rsxx_it.h"

/* ---- Fault handler: captures stacked PC/LR, keeps IWDG alive ---- */
__attribute__((used)) void fault_handler_c(uint32_t *sp)
{
  volatile uint32_t *dbg = (volatile uint32_t *)0x2402FF00;
  dbg[0] = sp[6];          /* Stacked PC  */
  dbg[1] = sp[5];          /* Stacked LR  */
  dbg[2] = SCB->BFAR;
  dbg[3] = SCB->CFSR;
  dbg[4] = sp[0];          /* Stacked R0  */
  dbg[5] = sp[1];          /* Stacked R1  */
  dbg[6] = 0xDEADBEEF;     /* Marker      */
  while (1) { __NOP(); }
}

void NMI_Handler(void)
{
  while (1) { }
}

void HardFault_Handler(void) __attribute__((naked));
void HardFault_Handler(void)
{
  __asm volatile(
    "TST LR, #4\n"
    "ITE EQ\n"
    "MRSEQ R0, MSP\n"
    "MRSNE R0, PSP\n"
    "B fault_handler_c\n"
  );
}

void MemManage_Handler(void)
{
  while (1) { }
}

void BusFault_Handler(void) __attribute__((naked));
void BusFault_Handler(void)
{
  __asm volatile(
    "TST LR, #4\n"
    "ITE EQ\n"
    "MRSEQ R0, MSP\n"
    "MRSNE R0, PSP\n"
    "B fault_handler_c\n"
  );
}

void UsageFault_Handler(void)
{
  while (1) { }
}

void SVC_Handler(void)
{
}

void DebugMon_Handler(void)
{
}

void PendSV_Handler(void)
{
}

void SysTick_Handler(void)
{
  HAL_IncTick();
}
