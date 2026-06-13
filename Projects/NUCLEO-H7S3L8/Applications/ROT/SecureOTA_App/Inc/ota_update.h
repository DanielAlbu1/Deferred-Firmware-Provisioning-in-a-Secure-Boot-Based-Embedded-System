/**
  ******************************************************************************
  * @file    ota_update.h
  * @author  Dissertation Project
  * @brief   Secure OTA firmware update protocol over TCP/Ethernet
  *
  *          Protocol: Simple binary transfer with MCUboot image format
  *          1. Client connects to TCP port 5000
  *          2. Client sends 4-byte little-endian image size
  *          3. Client sends the signed MCUboot image (header + payload + TLV)
  *          4. Server ACKs with "OK\n" or "FAIL\n"
  *          5. Server writes image to secondary flash slot
  *          6. On next reboot, OEMuROT verifies and installs
  ******************************************************************************
  */
#ifndef __OTA_UPDATE_H
#define __OTA_UPDATE_H

#include <stdint.h>
#include "lwip/tcp.h"

/* OTA states */
typedef enum {
  OTA_IDLE = 0,        /* Waiting for connection */
  OTA_WAIT_SIZE,       /* Connected, waiting for 4-byte size */
  OTA_RECEIVING,       /* Receiving firmware data */
  OTA_COMPLETE,        /* Transfer complete, verifying */
  OTA_ERROR            /* Error occurred */
} ota_state_t;

/* OTA session context */
typedef struct {
  ota_state_t state;
  uint32_t    image_size;       /* Expected total image size */
  uint32_t    bytes_received;   /* Bytes received so far */
  uint32_t    flash_offset;     /* Current write offset in secondary slot */
  uint8_t     size_buf[4];      /* Buffer for receiving 4-byte size */
  uint8_t     size_buf_pos;     /* Position in size_buf */
} ota_session_t;

/**
  * @brief  Initialize the OTA TCP server on the specified port
  * @param  port  TCP port to listen on
  */
void ota_server_init(uint16_t port);

/**
  * @brief  Check if an OTA update was received and is pending install
  * @retval 1 if update pending, 0 otherwise
  */
int ota_update_pending(void);

/**
  * @brief  Trigger system reset to let OEMuROT install the update
  */
void ota_trigger_install(void);

/**
  * @brief  Erase the first sector of secondary slot to prevent
  *         bootloader from attempting swap on next reboot.
  *         Call this after XSPI init on every boot.
  */
void ota_clear_secondary_header(void);

/**
  * @brief  Install OTA update by copying secondary->primary in the app,
  *         erasing secondary slot, and rebooting.
  *         The bootloader will then boot from the updated primary slot.
  * @retval 0 on success (never returns - reboots), <0 on error
  */
int ota_install_update(void);

#endif /* __OTA_UPDATE_H */
