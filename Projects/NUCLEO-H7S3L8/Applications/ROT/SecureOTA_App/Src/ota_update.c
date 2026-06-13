/**
  ******************************************************************************
  * @file    ota_update.c
  * @author  Dissertation Project
  * @brief   Secure OTA firmware update receiver over TCP/Ethernet
  *
  *          Receives a signed MCUboot image via TCP and writes it to the
  *          secondary flash slot. On reboot, OEMuROT_Boot verifies the
  *          signature and installs the update.
  *
  *          The image is NOT encrypted during transfer - only SIGNED.
  *          Encryption happens locally via MCE when OEMuROT writes to
  *          the primary slot (TRNG-generated AES key).
  *
  *          Security model:
  *          - Signing key (private) never leaves the trusted server
  *          - Only the public verification key is on the device
  *          - MCE encryption key is generated on-chip from TRNG + AHK
  *          - External flash content is always encrypted at rest
  ******************************************************************************
  */

#include "ota_update.h"
#include "main.h"
#include "crypto_verify.h"
#include <string.h>
#include <stdio.h>

/* Slot addresses in external flash */
#define PRIMARY_SLOT_BASE       0x90000000UL
#define SECONDARY_SLOT_BASE     0x90020000UL
#define SLOT_SIZE               0x00020000UL  /* 128 KB each */
#define SECONDARY_SLOT_SIZE     SLOT_SIZE
#define EXT_FLASH_SECTOR_SIZE   0x1000UL      /* 4 KB */
#define EXT_FLASH_PAGE_SIZE     256UL         /* 256 bytes */

/* XSPI1 handle (external flash on NUCLEO-H7S3L8) */
extern XSPI_HandleTypeDef hxspi1;

/* Write buffer - accumulate data before writing to flash (aligned to 16B) */
#define WRITE_BUF_SIZE          4096
static uint8_t write_buffer[WRITE_BUF_SIZE] __attribute__((aligned(16)));
static uint32_t write_buf_pos = 0;

/* Image verification buffer - store entire image in RAM for crypto check */
#define IMAGE_BUF_SIZE          SECONDARY_SLOT_SIZE
static uint8_t image_buffer[IMAGE_BUF_SIZE] __attribute__((aligned(4)));
static uint32_t image_buf_pos = 0;

/* Global OTA state */
static volatile int g_update_pending = 0;
static struct tcp_pcb *ota_pcb = NULL;

/* Forward declarations */
static err_t ota_accept_cb(void *arg, struct tcp_pcb *newpcb, err_t err);
static err_t ota_recv_cb(void *arg, struct tcp_pcb *tpcb, struct pbuf *p, err_t err);
static void  ota_err_cb(void *arg, err_t err);
static void  ota_close(struct tcp_pcb *tpcb, ota_session_t *session);
static int   ota_write_image_to_flash(const uint8_t *data, uint32_t size);
static int   ota_erase_secondary_slot(void);
static int   ota_flush_write_buffer(ota_session_t *session);
static int   flash_write_enable(void);
static int   flash_wait_ready(uint32_t timeout_ms);
static int   flash_read_data(uint32_t address, uint8_t *buf, uint32_t size);
static int   flash_erase_sector_cmd(uint32_t address);
static int   flash_program_page(uint32_t address, const uint8_t *data, uint32_t size);

/**
  * @brief  Initialize the OTA TCP server
  */
void ota_server_init(uint16_t port)
{
  ota_pcb = tcp_new();
  if (ota_pcb == NULL)
  {
    printf("[OTA] Error: cannot create PCB\r\n");
    return;
  }

  if (tcp_bind(ota_pcb, IP_ADDR_ANY, port) != ERR_OK)
  {
    printf("[OTA] Error: cannot bind to port %u\r\n", port);
    memp_free(MEMP_TCP_PCB, ota_pcb);
    ota_pcb = NULL;
    return;
  }

  ota_pcb = tcp_listen(ota_pcb);
  tcp_accept(ota_pcb, ota_accept_cb);

  printf("[OTA] Firmware update server listening on port %u\r\n", port);
}

int ota_update_pending(void)
{
  return g_update_pending;
}

void ota_trigger_install(void)
{
  printf("[OTA] Triggering reboot for firmware install...\r\n");
  HAL_Delay(100);
  NVIC_SystemReset();
}

void ota_clear_secondary_header(void)
{
  /* Read first 4 bytes of secondary slot to check if there's a valid MCUboot header */
  uint8_t hdr[4] = {0xFF, 0xFF, 0xFF, 0xFF};
  XSPI_RegularCmdTypeDef cmd = {0};

  cmd.OperationType    = HAL_XSPI_OPTYPE_COMMON_CFG;
  cmd.InstructionMode  = HAL_XSPI_INSTRUCTION_1_LINE;
  cmd.InstructionWidth = HAL_XSPI_INSTRUCTION_8_BITS;
  cmd.Instruction      = 0x13;  /* Read Data with 4-byte address */
  cmd.AddressMode      = HAL_XSPI_ADDRESS_1_LINE;
  cmd.AddressWidth     = HAL_XSPI_ADDRESS_32_BITS;
  cmd.Address          = SECONDARY_SLOT_BASE - 0x90000000UL;  /* 0x20000 */
  cmd.DataMode         = HAL_XSPI_DATA_1_LINE;
  cmd.DataLength       = 4;
  cmd.DummyCycles      = 0;

  if (HAL_XSPI_Command(&hxspi1, &cmd, 1000) == HAL_OK)
    HAL_XSPI_Receive(&hxspi1, hdr, 1000);

  /* MCUboot magic = 0x96F3B83D (LE: 3D B8 F3 96) */
  uint32_t magic = (uint32_t)hdr[0] | ((uint32_t)hdr[1] << 8) |
                   ((uint32_t)hdr[2] << 16) | ((uint32_t)hdr[3] << 24);
  if (magic != 0x96F3B83DUL)
  {
    /* No valid image in secondary slot — nothing to clear */
    return;
  }

  printf("[OTA] Clearing stale secondary slot header...\r\n");

  /* Erase first sector (4KB) to invalidate the MCUboot header */
  if (flash_write_enable() != 0)
    return;

  memset(&cmd, 0, sizeof(cmd));
  cmd.OperationType    = HAL_XSPI_OPTYPE_COMMON_CFG;
  cmd.InstructionMode  = HAL_XSPI_INSTRUCTION_1_LINE;
  cmd.InstructionWidth = HAL_XSPI_INSTRUCTION_8_BITS;
  cmd.Instruction      = 0x21;  /* 4KB Sector Erase with 4-byte address */
  cmd.AddressMode      = HAL_XSPI_ADDRESS_1_LINE;
  cmd.AddressWidth     = HAL_XSPI_ADDRESS_32_BITS;
  cmd.Address          = SECONDARY_SLOT_BASE - 0x90000000UL;
  cmd.DataMode         = HAL_XSPI_DATA_NONE;
  cmd.DummyCycles      = 0;

  if (HAL_XSPI_Command(&hxspi1, &cmd, HAL_XSPI_TIMEOUT_DEFAULT_VALUE) == HAL_OK)
  {
    if (flash_wait_ready(1000) == 0)
      printf("[OTA] Secondary slot header cleared\r\n");
    else
      printf("[OTA] Secondary slot erase timeout\r\n");
  }
}

/**
  * @brief  Install OTA update by copying secondary→primary in the app,
  *         then erasing secondary slot, then rebooting.
  *
  *         This bypasses the bootloader's own copy mechanism (which can't
  *         handle the XSPIM mux configuration on NUCLEO-H7S3L8).
  *
  *         The bootloader uses MCUBOOT_OVERWRITE_ONLY + LOAD_AND_RUN_INT_RAM:
  *         on reboot it validates primary, copies to SRAM3, and jumps.
  *         With an empty secondary slot it won't try to update.
  * @retval 0 on success, <0 on error
  */
int ota_install_update(void)
{
  /* Use the image_buffer (128KB) already in SRAM as a transfer buffer */
  const uint32_t sec_offset = SECONDARY_SLOT_BASE - 0x90000000UL;  /* 0x20000 */
  const uint32_t pri_offset = PRIMARY_SLOT_BASE   - 0x90000000UL;  /* 0x00000 */
  const uint32_t num_sectors = SLOT_SIZE / EXT_FLASH_SECTOR_SIZE;   /* 32 */
  uint32_t addr, i;

  printf("[OTA] Installing update: secondary(0x%lx) -> primary(0x%lx), %lu KB\r\n",
         (unsigned long)sec_offset, (unsigned long)pri_offset,
         (unsigned long)(SLOT_SIZE / 1024));
  printf("[TIMING] install_start_tick=%lu\r\n", (unsigned long)HAL_GetTick());

  /* Step 1: Read entire secondary slot into RAM */
  printf("[OTA] Reading secondary slot...\r\n");
  for (addr = 0; addr < SLOT_SIZE; addr += EXT_FLASH_PAGE_SIZE)
  {
    if (flash_read_data(sec_offset + addr, &image_buffer[addr], EXT_FLASH_PAGE_SIZE) != 0)
    {
      printf("[OTA] Read fail at offset 0x%lx\r\n", (unsigned long)addr);
      return -1;
    }
    if ((addr % (16 * 1024)) == 0 && addr > 0)
      printf("[OTA] Read: %lu / %lu KB\r\n",
             (unsigned long)(addr / 1024), (unsigned long)(SLOT_SIZE / 1024));
  }
  printf("[OTA] Read complete\r\n");
  printf("[TIMING] sec_read_done_tick=%lu\r\n", (unsigned long)HAL_GetTick());

  /* Validate that we read a valid MCUboot image */
  uint32_t magic = (uint32_t)image_buffer[0] | ((uint32_t)image_buffer[1] << 8) |
                   ((uint32_t)image_buffer[2] << 16) | ((uint32_t)image_buffer[3] << 24);
  if (magic != 0x96F3B83DUL)
  {
    printf("[OTA] Invalid secondary image magic: 0x%08lx\r\n", (unsigned long)magic);
    return -2;
  }

  /* Step 2: Erase primary slot */
  printf("[OTA] Erasing primary slot (%lu sectors)...\r\n", (unsigned long)num_sectors);
  for (i = 0; i < num_sectors; i++)
  {
    if (flash_erase_sector_cmd(pri_offset + i * EXT_FLASH_SECTOR_SIZE) != 0)
    {
      printf("[OTA] Primary erase fail at sector %lu\r\n", (unsigned long)i);
      return -3;
    }
  }
  printf("[OTA] Primary slot erased\r\n");
  printf("[TIMING] pri_erase_done_tick=%lu\r\n", (unsigned long)HAL_GetTick());

  /* Step 3: Write image to primary slot */
  printf("[OTA] Writing to primary slot...\r\n");
  for (addr = 0; addr < SLOT_SIZE; addr += EXT_FLASH_PAGE_SIZE)
  {
    if (flash_program_page(pri_offset + addr, &image_buffer[addr], EXT_FLASH_PAGE_SIZE) != 0)
    {
      printf("[OTA] Primary write fail at offset 0x%lx\r\n", (unsigned long)addr);
      return -4;
    }
    if ((addr % (16 * 1024)) == 0 && addr > 0)
      printf("[OTA] Write: %lu / %lu KB\r\n",
             (unsigned long)(addr / 1024), (unsigned long)(SLOT_SIZE / 1024));
  }
  printf("[OTA] Primary slot written\r\n");
  printf("[TIMING] pri_write_done_tick=%lu\r\n", (unsigned long)HAL_GetTick());

  /* Step 4: Verify by reading back and comparing */
  printf("[OTA] Verifying...\r\n");
  {
    uint8_t verify_buf[EXT_FLASH_PAGE_SIZE];
    for (addr = 0; addr < SLOT_SIZE; addr += EXT_FLASH_PAGE_SIZE)
    {
      if (flash_read_data(pri_offset + addr, verify_buf, EXT_FLASH_PAGE_SIZE) != 0)
      {
        printf("[OTA] Verify read fail at 0x%lx\r\n", (unsigned long)addr);
        return -5;
      }
      if (memcmp(&image_buffer[addr], verify_buf, EXT_FLASH_PAGE_SIZE) != 0)
      {
        printf("[OTA] Verify mismatch at offset 0x%lx\r\n", (unsigned long)addr);
        return -6;
      }
    }
  }
  printf("[OTA] Verification OK\r\n");
  printf("[TIMING] pri_verify_done_tick=%lu\r\n", (unsigned long)HAL_GetTick());

  /* Step 5: Erase secondary slot (so bootloader won't try to update) */
  printf("[OTA] Erasing secondary slot...\r\n");
  for (i = 0; i < num_sectors; i++)
  {
    if (flash_erase_sector_cmd(sec_offset + i * EXT_FLASH_SECTOR_SIZE) != 0)
    {
      printf("[OTA] Secondary erase fail at sector %lu\r\n", (unsigned long)i);
      return -7;
    }
  }
  printf("[OTA] Secondary slot erased\r\n");
  printf("[TIMING] sec_erase_done_tick=%lu\r\n", (unsigned long)HAL_GetTick());

  printf("[TIMING] install_complete_tick=%lu\r\n", (unsigned long)HAL_GetTick());
  printf("[OTA] *** Update installed successfully! Rebooting... ***\r\n");
  HAL_Delay(200);
  NVIC_SystemReset();

  /* Never reached */
  return 0;
}

/* ---------- TCP Callbacks ---------- */

static err_t ota_accept_cb(void *arg, struct tcp_pcb *newpcb, err_t err)
{
  ota_session_t *session;
  LWIP_UNUSED_ARG(arg);
  LWIP_UNUSED_ARG(err);

  tcp_setprio(newpcb, TCP_PRIO_MIN);

  session = (ota_session_t *)mem_malloc(sizeof(ota_session_t));
  if (session == NULL)
  {
    tcp_abort(newpcb);
    return ERR_MEM;
  }

  memset(session, 0, sizeof(ota_session_t));
  session->state = OTA_WAIT_SIZE;
  image_buf_pos = 0;

  tcp_arg(newpcb, session);
  tcp_recv(newpcb, ota_recv_cb);
  tcp_err(newpcb, ota_err_cb);

  printf("[OTA] Client connected, waiting for image size...\r\n");
  printf("[TIMING] connect_tick=%lu\r\n", (unsigned long)HAL_GetTick());
  return ERR_OK;
}

static err_t ota_recv_cb(void *arg, struct tcp_pcb *tpcb, struct pbuf *p, err_t err)
{
  ota_session_t *session = (ota_session_t *)arg;

  if (session == NULL)
  {
    if (p != NULL) pbuf_free(p);
    return ERR_ARG;
  }

  /* Connection closed by remote */
  if (p == NULL)
  {
    ota_close(tpcb, session);
    return ERR_OK;
  }

  if (err != ERR_OK)
  {
    pbuf_free(p);
    return err;
  }

  /* Process received data based on current state */
  struct pbuf *q = p;
  uint32_t offset = 0;

  while (q != NULL)
  {
    uint8_t *data = (uint8_t *)q->payload;
    uint32_t len = q->len;
    uint32_t pos = 0;

    while (pos < len)
    {
      switch (session->state)
      {
        case OTA_WAIT_SIZE:
        {
          /* Accumulate 4-byte image size (little-endian) */
          while (pos < len && session->size_buf_pos < 4)
          {
            session->size_buf[session->size_buf_pos++] = data[pos++];
          }

          if (session->size_buf_pos == 4)
          {
            session->image_size = (uint32_t)session->size_buf[0]
                                | ((uint32_t)session->size_buf[1] << 8)
                                | ((uint32_t)session->size_buf[2] << 16)
                                | ((uint32_t)session->size_buf[3] << 24);

            if (session->image_size == 0 || session->image_size > SECONDARY_SLOT_SIZE)
            {
              printf("[OTA] Error: invalid image size %lu\r\n",
                     (unsigned long)session->image_size);
              tcp_write(tpcb, "FAIL:SIZE\n", 10, TCP_WRITE_FLAG_COPY);
              tcp_output(tpcb);
              session->state = OTA_ERROR;
              break;
            }

            printf("[OTA] Expecting %lu bytes, receiving firmware...\r\n",
                   (unsigned long)session->image_size);

            /* Erase moved to after verification */
            session->state = OTA_RECEIVING;
            session->bytes_received = 0;
            session->flash_offset = 0;
            write_buf_pos = 0;
            image_buf_pos = 0;
          }
          break;
        }

        case OTA_RECEIVING:
        {
          uint32_t remaining = session->image_size - session->bytes_received;
          uint32_t chunk = len - pos;
          if (chunk > remaining) chunk = remaining;

          /* Buffer in RAM for verification before flash write */
          if (image_buf_pos + chunk <= IMAGE_BUF_SIZE)
          {
            memcpy(&image_buffer[image_buf_pos], &data[pos], chunk);
            image_buf_pos += chunk;
          }

          session->bytes_received += chunk;
          pos += chunk;

          /* Progress indicator every 16KB */
          if ((session->bytes_received % (16 * 1024)) == 0 || 
              session->bytes_received == session->image_size)
          {
            printf("[OTA] Progress: %lu / %lu bytes (%lu%%)\r\n",
                   (unsigned long)session->bytes_received,
                   (unsigned long)session->image_size,
                   (unsigned long)(session->bytes_received * 100 / session->image_size));
          }

          /* Check if complete */
          if (session->bytes_received >= session->image_size)
          {
            printf("[OTA] Transfer complete. Verifying image...\r\n");
            printf("[TIMING] transfer_done_tick=%lu\r\n", (unsigned long)HAL_GetTick());

            /* --- Cryptographic verification --- */
            uint8_t maj, min;
            uint16_t rev;
            verify_result_t vr = crypto_verify_image(image_buffer, image_buf_pos,
                                                      &maj, &min, &rev);
            if (vr != VERIFY_OK)
            {
              char fail_msg[64];
              int flen = snprintf(fail_msg, sizeof(fail_msg),
                                  "FAIL:%s\n", crypto_verify_str(vr));
              printf("[OTA] *** VERIFICATION FAILED: %s ***\r\n",
                     crypto_verify_str(vr));
              tcp_write(tpcb, fail_msg, flen, TCP_WRITE_FLAG_COPY);
              tcp_output(tpcb);
              session->state = OTA_ERROR;
              break;
            }

            printf("[TIMING] verify_done_tick=%lu\r\n", (unsigned long)HAL_GetTick());
            printf("[OTA] Image v%u.%u.%u VERIFIED - signature check PASSED\r\n",
                   maj, min, rev);

            /* Write verified image to secondary flash slot */
            {
              int fret = ota_write_image_to_flash(image_buffer, image_buf_pos);
              if (fret != 0)
              {
                char fail_msg[64];
                int flen = snprintf(fail_msg, sizeof(fail_msg),
                                    "FAIL:FLASH_%d\n", fret);
                tcp_write(tpcb, fail_msg, flen, TCP_WRITE_FLAG_COPY);
                tcp_output(tpcb);
                session->state = OTA_ERROR;
                break;
              }
            }

            session->state = OTA_COMPLETE;
            g_update_pending = 1;
            {
              char ok_msg[64];
              int olen = snprintf(ok_msg, sizeof(ok_msg),
                                  "OK:v%u.%u.%u\n", maj, min, rev);
              tcp_write(tpcb, ok_msg, olen, TCP_WRITE_FLAG_COPY);
            }
            tcp_output(tpcb);
          }
          break;
        }

        case OTA_ERROR:
        case OTA_COMPLETE:
          /* Discard any remaining data */
          pos = len;
          break;

        default:
          pos = len;
          break;
      }
    }
    q = q->next;
  }

  tcp_recved(tpcb, p->tot_len);
  pbuf_free(p);
  return ERR_OK;
}

static void ota_err_cb(void *arg, err_t err)
{
  ota_session_t *session = (ota_session_t *)arg;
  LWIP_UNUSED_ARG(err);
  printf("[OTA] Connection error\r\n");
  if (session != NULL)
  {
    mem_free(session);
  }
}

static void ota_close(struct tcp_pcb *tpcb, ota_session_t *session)
{
  tcp_arg(tpcb, NULL);
  tcp_recv(tpcb, NULL);
  tcp_err(tpcb, NULL);
  tcp_close(tpcb);
  if (session != NULL)
  {
    mem_free(session);
  }
}

/* ---------- Flash Operations ---------- */

/**
  * @brief  Send Write Enable command (SPI 1-1-1 mode)
  */
static int flash_write_enable(void)
{
  XSPI_RegularCmdTypeDef cmd = {0};
  cmd.OperationType    = HAL_XSPI_OPTYPE_COMMON_CFG;
  cmd.InstructionMode  = HAL_XSPI_INSTRUCTION_1_LINE;
  cmd.InstructionWidth = HAL_XSPI_INSTRUCTION_8_BITS;
  cmd.Instruction      = 0x06;
  cmd.AddressMode      = HAL_XSPI_ADDRESS_NONE;
  cmd.DataMode         = HAL_XSPI_DATA_NONE;
  cmd.DummyCycles      = 0;

  if (HAL_XSPI_Command(&hxspi1, &cmd, HAL_XSPI_TIMEOUT_DEFAULT_VALUE) != HAL_OK)
  {
    printf("[FLASH] WE fail s=0x%x e=0x%lx\r\n",
           hxspi1.State, (unsigned long)hxspi1.ErrorCode);
    return -1;
  }
  return 0;
}

/**
  * @brief  Poll WIP bit in Status Register (SPI 1-1-1 mode)
  */
static int flash_wait_ready(uint32_t timeout_ms)
{
  XSPI_RegularCmdTypeDef cmd = {0};
  XSPI_AutoPollingTypeDef poll = {0};

  cmd.OperationType    = HAL_XSPI_OPTYPE_COMMON_CFG;
  cmd.InstructionMode  = HAL_XSPI_INSTRUCTION_1_LINE;
  cmd.InstructionWidth = HAL_XSPI_INSTRUCTION_8_BITS;
  cmd.Instruction      = 0x05; /* Read Status Register */
  cmd.AddressMode      = HAL_XSPI_ADDRESS_NONE;
  cmd.DataMode         = HAL_XSPI_DATA_1_LINE;
  cmd.DataLength       = 1;
  cmd.DummyCycles      = 0;

  if (HAL_XSPI_Command(&hxspi1, &cmd, HAL_XSPI_TIMEOUT_DEFAULT_VALUE) != HAL_OK)
  {
    printf("[FLASH] RDSR cmd fail\r\n");
    return -1;
  }

  poll.MatchValue    = 0x00;
  poll.MatchMask     = 0x01; /* WIP bit */
  poll.MatchMode     = HAL_XSPI_MATCH_MODE_AND;
  poll.AutomaticStop = HAL_XSPI_AUTOMATIC_STOP_ENABLE;
  poll.IntervalTime  = 0x10;

  if (HAL_XSPI_AutoPolling(&hxspi1, &poll, timeout_ms) != HAL_OK)
  {
    printf("[FLASH] Poll fail s=0x%x e=0x%lx\r\n",
           hxspi1.State, (unsigned long)hxspi1.ErrorCode);
    return -1;
  }
  return 0;
}

/**
  * @brief  Read data from external flash (SPI 1-1-1 with 4-byte address)
  * @param  address  Flash address relative to XSPI base (0x90000000)
  * @param  buf      Destination buffer
  * @param  size     Number of bytes to read
  */
static int flash_read_data(uint32_t address, uint8_t *buf, uint32_t size)
{
  XSPI_RegularCmdTypeDef cmd = {0};

  cmd.OperationType    = HAL_XSPI_OPTYPE_COMMON_CFG;
  cmd.InstructionMode  = HAL_XSPI_INSTRUCTION_1_LINE;
  cmd.InstructionWidth = HAL_XSPI_INSTRUCTION_8_BITS;
  cmd.Instruction      = 0x13;  /* Read Data with 4-byte address */
  cmd.AddressMode      = HAL_XSPI_ADDRESS_1_LINE;
  cmd.AddressWidth     = HAL_XSPI_ADDRESS_32_BITS;
  cmd.Address          = address;
  cmd.DataMode         = HAL_XSPI_DATA_1_LINE;
  cmd.DataLength       = size;
  cmd.DummyCycles      = 0;

  if (HAL_XSPI_Command(&hxspi1, &cmd, HAL_XSPI_TIMEOUT_DEFAULT_VALUE) != HAL_OK)
    return -1;

  if (HAL_XSPI_Receive(&hxspi1, buf, HAL_XSPI_TIMEOUT_DEFAULT_VALUE) != HAL_OK)
    return -1;

  return 0;
}

/**
  * @brief  Erase a 4KB sector (SPI 1-1-1 with 4-byte address)
  */
static int flash_erase_sector_cmd(uint32_t address)
{
  XSPI_RegularCmdTypeDef cmd = {0};

  if (flash_write_enable() != 0)
    return -1;

  cmd.OperationType    = HAL_XSPI_OPTYPE_COMMON_CFG;
  cmd.InstructionMode  = HAL_XSPI_INSTRUCTION_1_LINE;
  cmd.InstructionWidth = HAL_XSPI_INSTRUCTION_8_BITS;
  cmd.Instruction      = 0x21; /* 4KB Sector Erase with 4-byte address */
  cmd.AddressMode      = HAL_XSPI_ADDRESS_1_LINE;
  cmd.AddressWidth     = HAL_XSPI_ADDRESS_32_BITS;
  cmd.Address          = address;
  cmd.DataMode         = HAL_XSPI_DATA_NONE;
  cmd.DummyCycles      = 0;

  if (HAL_XSPI_Command(&hxspi1, &cmd, HAL_XSPI_TIMEOUT_DEFAULT_VALUE) != HAL_OK)
    return -1;

  return flash_wait_ready(1000);
}

/**
  * @brief  Program a page (SPI 1-1-1 with 4-byte address, max 256 bytes)
  */
static int flash_program_page(uint32_t address, const uint8_t *data, uint32_t size)
{
  XSPI_RegularCmdTypeDef cmd = {0};

  if (size == 0 || size > EXT_FLASH_PAGE_SIZE)
    return -1;

  if (flash_write_enable() != 0)
    return -1;

  cmd.OperationType    = HAL_XSPI_OPTYPE_COMMON_CFG;
  cmd.InstructionMode  = HAL_XSPI_INSTRUCTION_1_LINE;
  cmd.InstructionWidth = HAL_XSPI_INSTRUCTION_8_BITS;
  cmd.Instruction      = 0x12; /* Page Program with 4-byte address */
  cmd.AddressMode      = HAL_XSPI_ADDRESS_1_LINE;
  cmd.AddressWidth     = HAL_XSPI_ADDRESS_32_BITS;
  cmd.Address          = address;
  cmd.DataMode         = HAL_XSPI_DATA_1_LINE;
  cmd.DataLength       = size;
  cmd.DummyCycles      = 0;

  if (HAL_XSPI_Command(&hxspi1, &cmd, HAL_XSPI_TIMEOUT_DEFAULT_VALUE) != HAL_OK)
    return -1;

  if (HAL_XSPI_Transmit(&hxspi1, (uint8_t *)data, HAL_XSPI_TIMEOUT_DEFAULT_VALUE) != HAL_OK)
    return -1;

  return flash_wait_ready(100);
}

static int ota_erase_secondary_slot(void)
{
  /*
   * The secondary slot has NO MCE encryption (MCE_NO_CIPHER),
   * so we write/erase directly to the flash address space.
   * Address is relative to XSPI1 base (0x90000000).
   */
  uint32_t flash_addr = SECONDARY_SLOT_BASE - 0x90000000UL;
  uint32_t end_addr = flash_addr + SECONDARY_SLOT_SIZE;
  uint32_t sector_num = 0;

  while (flash_addr < end_addr)
  {
    if (flash_erase_sector_cmd(flash_addr) != 0)
    {
      printf("[OTA] Erase fail at sector %lu (0x%lx)\r\n",
             (unsigned long)sector_num, (unsigned long)flash_addr);
      return -1;
    }
    sector_num++;
    flash_addr += EXT_FLASH_SECTOR_SIZE;
  }
  printf("[OTA] All %lu sectors erased\r\n", (unsigned long)sector_num);
  return 0;
}

static int ota_flush_write_buffer(ota_session_t *session)
{
  uint32_t flash_addr = (SECONDARY_SLOT_BASE - 0x90000000UL) + session->flash_offset;
  uint32_t remaining = write_buf_pos;
  uint32_t offset = 0;

  /* Pad to even size for DTR mode (must be even number of bytes) */
  if (remaining & 1)
  {
    write_buffer[remaining] = 0xFF;
    remaining++;
  }

  /* Program page by page */
  while (offset < remaining)
  {
    uint32_t chunk = remaining - offset;
    if (chunk > EXT_FLASH_PAGE_SIZE)
      chunk = EXT_FLASH_PAGE_SIZE;

    /* Align to page boundary */
    uint32_t page_remain = EXT_FLASH_PAGE_SIZE - ((flash_addr + offset) % EXT_FLASH_PAGE_SIZE);
    if (chunk > page_remain)
      chunk = page_remain;

    if (flash_program_page(flash_addr + offset, &write_buffer[offset], chunk) != 0)
    {
      return -1;
    }
    offset += chunk;
  }

  session->flash_offset += write_buf_pos;
  write_buf_pos = 0;
  return 0;
}

static int ota_write_image_to_flash(const uint8_t *data, uint32_t size)
{
  uint32_t flash_addr = SECONDARY_SLOT_BASE - 0x90000000UL;
  uint32_t written = 0;

  printf("[OTA] XSPI state=0x%x err=0x%lx\r\n",
         hxspi1.State, (unsigned long)hxspi1.ErrorCode);
  /* Flush D-Cache to ensure XSPI handle struct is written back to SRAM */
  SCB_CleanDCache();
  /* Store instance+state in AHB SRAM for SWD debug */
  *(volatile uint32_t *)0x30007F00 = (uint32_t)(uintptr_t)hxspi1.Instance;
  *(volatile uint32_t *)0x30007F04 = hxspi1.State;
  *(volatile uint32_t *)0x30007F08 = hxspi1.ErrorCode;

  /* Quick JEDEC ID check to verify flash communication */
  {
    XSPI_RegularCmdTypeDef tcmd = {0};
    uint8_t id[3] = {0};
    HAL_StatusTypeDef r1, r2;
    tcmd.OperationType    = HAL_XSPI_OPTYPE_COMMON_CFG;
    tcmd.InstructionMode  = HAL_XSPI_INSTRUCTION_1_LINE;
    tcmd.InstructionWidth = HAL_XSPI_INSTRUCTION_8_BITS;
    tcmd.Instruction      = 0x9F;
    tcmd.AddressMode      = HAL_XSPI_ADDRESS_NONE;
    tcmd.DataMode         = HAL_XSPI_DATA_1_LINE;
    tcmd.DataLength       = 3;
    tcmd.DummyCycles      = 0;
    r1 = HAL_XSPI_Command(&hxspi1, &tcmd, HAL_XSPI_TIMEOUT_DEFAULT_VALUE);
    r2 = (r1 == HAL_OK) ? HAL_XSPI_Receive(&hxspi1, id, HAL_XSPI_TIMEOUT_DEFAULT_VALUE) : HAL_ERROR;
    printf("[OTA] JEDEC: r1=%d r2=%d ID=%02X %02X %02X inst=0x%lx state=0x%x\r\n",
           r1, r2, id[0], id[1], id[2],
           (unsigned long)(uintptr_t)hxspi1.Instance, hxspi1.State);
    *(volatile uint32_t *)0x30007F0C = ((uint32_t)r1 << 16) | r2;
    *(volatile uint32_t *)0x30007F10 = ((uint32_t)id[0] << 16) |
                                        ((uint32_t)id[1] << 8) | id[2];
    *(volatile uint32_t *)0x30007F14 = hxspi1.State;
    if (r1 != HAL_OK || r2 != HAL_OK)
    {
      printf("[OTA] *** Flash not responding! ***\r\n");
      return -3;
    }
  }

  printf("[OTA] Erasing secondary slot (0x%lx, %lu sectors)...\r\n",
         (unsigned long)flash_addr,
         (unsigned long)(SECONDARY_SLOT_SIZE / EXT_FLASH_SECTOR_SIZE));
  printf("[TIMING] sec_erase_start_tick=%lu\r\n", (unsigned long)HAL_GetTick());
  if (ota_erase_secondary_slot() != 0)
  {
    printf("[OTA] *** ERASE FAILED ***\r\n");
    return -1;
  }

  printf("[TIMING] sec_flash_erase_done_tick=%lu\r\n", (unsigned long)HAL_GetTick());
  printf("[OTA] Writing %lu bytes to flash...\r\n", (unsigned long)size);
  while (written < size)
  {
    uint32_t chunk = size - written;
    if (chunk > EXT_FLASH_PAGE_SIZE) chunk = EXT_FLASH_PAGE_SIZE;

    if (flash_program_page(flash_addr + written, &data[written], chunk) != 0)
    {
      printf("[OTA] Flash write failed at offset 0x%lx\r\n", (unsigned long)written);
      return -2;
    }
    written += chunk;

    /* Progress every 16KB */
    if ((written % (16 * 1024)) == 0)
    {
      printf("[OTA] Flash: %lu / %lu bytes\r\n",
             (unsigned long)written, (unsigned long)size);
    }
  }
  printf("[OTA] Flash write complete\r\n");
  printf("[TIMING] flash_write_done_tick=%lu\r\n", (unsigned long)HAL_GetTick());
  return 0;
}
