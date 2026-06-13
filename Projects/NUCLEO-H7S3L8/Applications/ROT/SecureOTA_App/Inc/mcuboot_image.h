/**
  ******************************************************************************
  * @file    mcuboot_image.h
  * @brief   MCUboot image format definitions for OTA verification
  ******************************************************************************
  */
#ifndef MCUBOOT_IMAGE_H
#define MCUBOOT_IMAGE_H

#include <stdint.h>

#define IMAGE_MAGIC              0x96f3b83dUL
#define IMAGE_TLV_INFO_MAGIC     0x6907

/* TLV types */
#define IMAGE_TLV_KEYHASH        0x01
#define IMAGE_TLV_SHA256         0x10
#define IMAGE_TLV_ECDSA256       0x22

/* Header flags */
#define IMAGE_F_RAM_LOAD         0x00000020

struct image_version {
  uint8_t  iv_major;
  uint8_t  iv_minor;
  uint16_t iv_revision;
  uint32_t iv_build_num;
};

/** MCUboot image header - 32 bytes, little-endian */
struct image_header {
  uint32_t ih_magic;
  uint32_t ih_load_addr;
  uint16_t ih_hdr_size;
  uint16_t ih_protect_tlv_size;
  uint32_t ih_img_size;
  uint32_t ih_flags;
  struct image_version ih_ver;
  uint32_t _pad1;
};

/** TLV area info header */
struct image_tlv_info {
  uint16_t it_magic;
  uint16_t it_tlv_tot;
};

/** Individual TLV entry */
struct image_tlv {
  uint16_t it_type;
  uint16_t it_len;
};

#endif /* MCUBOOT_IMAGE_H */
