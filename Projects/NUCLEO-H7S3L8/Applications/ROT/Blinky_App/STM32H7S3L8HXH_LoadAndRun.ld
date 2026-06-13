/*
******************************************************************************
**  Linker script for SecureOTA_App - LOAD_AND_RUN_INT_RAM mode
**
**  OEMiROT_Boot copies the signed image from external flash (primary slot)
**  to SRAM3 (0x24040000) and jumps there. Code + rodata execute from SRAM3.
**  Data (.data/.bss) and LwIP sections go to AXI SRAM1/SRAM2.
**
**  Memory map (under OEMiROT LOAD_AND_RUN_INT_RAM):
**    SRAM3: 0x24040000 - 0x2405FFFF (128 KB) - code execution
**    SRAM1: 0x24000000 - 0x2401FFFF (128 KB) - data/bss
**    DTCM:  0x20000000 - 0x2000FFFF (64 KB)  - stack
**    AHB SRAM2: 0x30000000 - 0x30007FFF (32 KB) - conf flag, RAMECC
******************************************************************************
*/

ENTRY(Reset_Handler)

IMAGE_HEADER_SIZE = 0x400;       /* MCUboot header size */

/* Highest address of the user mode stack */
_estack = ORIGIN(DTCM) + LENGTH(DTCM);

_Min_Heap_Size = 0x400;
_Min_Stack_Size = 0x800;

/*
 * OEMiROT copies from primary_slot (0x90000000) to SRAM3 (0x24040000).
 * Code starts after the 0x400 MCUboot header.
 */
__FLASH_BEGIN = 0x24040000 + IMAGE_HEADER_SIZE;
__FLASH_SIZE  = 0x20000 - IMAGE_HEADER_SIZE;  /* 128KB - header = 127KB */

__RAM_BEGIN   = 0x24000000;
__RAM_SIZE    = 0x40000;     /* 256 KB AXI SRAM1+SRAM2 for data + LwIP */

MEMORY
{
  FLASH     (rx)  : ORIGIN = __FLASH_BEGIN,  LENGTH = __FLASH_SIZE
  RAM       (xrw) : ORIGIN = __RAM_BEGIN,    LENGTH = __RAM_SIZE
  ITCM      (xrw) : ORIGIN = 0x00000000,    LENGTH = 0x00010000
  DTCM       (rw) : ORIGIN = 0x20000000,    LENGTH = 0x00010000
  SRAMAHB    (rw) : ORIGIN = 0x30000000,    LENGTH = 0x00008000
  BKPSRAM    (rw) : ORIGIN = 0x38800000,    LENGTH = 0x00001000
}

SECTIONS
{
  /* Startup code */
  .isr_vector :
  {
    . = ALIGN(4);
    KEEP(*(.isr_vector))
    . = ALIGN(4);
  } >FLASH

  /* Program code */
  .text :
  {
    . = ALIGN(4);
    *(.text)
    *(.text*)
    *(.glue_7)
    *(.glue_7t)
    *(.eh_frame)
    KEEP (*(.init))
    KEEP (*(.fini))
    . = ALIGN(4);
    _etext = .;
  } >FLASH

  /* Constants */
  .rodata :
  {
    . = ALIGN(4);
    *(.rodata)
    *(.rodata*)
    . = ALIGN(4);
  } >FLASH

  .ARM.extab (READONLY) :
  {
    . = ALIGN(4);
    *(.ARM.extab* .gnu.linkonce.armextab.*)
    . = ALIGN(4);
  } >FLASH

  .ARM (READONLY) :
  {
    . = ALIGN(4);
    __exidx_start = .;
    *(.ARM.exidx*)
    __exidx_end = .;
    . = ALIGN(4);
  } >FLASH

  .preinit_array (READONLY) :
  {
    . = ALIGN(4);
    PROVIDE_HIDDEN (__preinit_array_start = .);
    KEEP (*(.preinit_array*))
    PROVIDE_HIDDEN (__preinit_array_end = .);
    . = ALIGN(4);
  } >FLASH

  .init_array (READONLY) :
  {
    . = ALIGN(4);
    PROVIDE_HIDDEN (__init_array_start = .);
    KEEP (*(SORT(.init_array.*)))
    KEEP (*(.init_array*))
    PROVIDE_HIDDEN (__init_array_end = .);
    . = ALIGN(4);
  } >FLASH

  .fini_array (READONLY) :
  {
    . = ALIGN(4);
    PROVIDE_HIDDEN (__fini_array_start = .);
    KEEP (*(SORT(.fini_array.*)))
    KEEP (*(.fini_array*))
    PROVIDE_HIDDEN (__fini_array_end = .);
    . = ALIGN(4);
  } >FLASH

  /* Used by the startup to initialize data */
  _sidata = LOADADDR(.data);

  /* Initialized data - stored in FLASH (SRAM3), copied to RAM at startup */
  .data :
  {
    . = ALIGN(4);
    _sdata = .;
    *(.data)
    *(.data*)
    *(.RamFunc)
    *(.RamFunc*)
    . = ALIGN(4);
    _edata = .;
  } >RAM AT> FLASH

  /* Uninitialized data */
  . = ALIGN(4);
  .bss :
  {
    _sbss = .;
    __bss_start__ = _sbss;
    *(.bss)
    *(.bss*)
    *(COMMON)
    . = ALIGN(4);
    _ebss = .;
    __bss_end__ = _ebss;
  } >RAM

  /* Stack and heap in DTCM */
  ._user_heap_stack :
  {
    . = ALIGN(8);
    PROVIDE ( end = . );
    PROVIDE ( _end = . );
    . = . + _Min_Heap_Size;
    . = . + _Min_Stack_Size;
    . = ALIGN(8);
  } >DTCM

  /* ETH DMA descriptors and LwIP RX pool in AHB SRAM (non-cacheable) */
  .lwip_sec (NOLOAD) :
  {
    . = ABSOLUTE(0x30000000);
    *(.RxDescripSection)

    . = ABSOLUTE(0x30000200);
    *(.TxDescripSection)

    . = ABSOLUTE(0x30000400);
    *(.Rx_PoolSection)
  } >SRAMAHB

  /DISCARD/ :
  {
    libc.a ( * )
    libm.a ( * )
    libgcc.a ( * )
  }

  .ARM.attributes 0 : { *(.ARM.attributes) }
}
