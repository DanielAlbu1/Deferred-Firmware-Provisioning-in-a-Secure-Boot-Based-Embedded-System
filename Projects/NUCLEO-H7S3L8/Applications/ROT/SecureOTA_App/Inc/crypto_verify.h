/**
  ******************************************************************************
  * @file    crypto_verify.h
  * @brief   Firmware image cryptographic verification (SHA-256 + ECDSA-P256)
  ******************************************************************************
  */
#ifndef CRYPTO_VERIFY_H
#define CRYPTO_VERIFY_H

#include <stdint.h>

typedef enum {
  VERIFY_OK = 0,
  VERIFY_BAD_MAGIC,
  VERIFY_BAD_HEADER,
  VERIFY_NO_SHA256_TLV,
  VERIFY_SHA256_MISMATCH,
  VERIFY_NO_ECDSA_TLV,
  VERIFY_ECDSA_FAIL,
  VERIFY_CRYPTO_ERROR
} verify_result_t;

/**
  * @brief  Initialize the HASH peripheral for SHA-256
  */
void crypto_init(void);

/**
  * @brief  Verify a MCUboot-signed firmware image
  * @param  image     Pointer to complete image (header + payload + TLV)
  * @param  total_len Total length of image data
  * @param  out_major Extracted firmware major version (can be NULL)
  * @param  out_minor Extracted firmware minor version (can be NULL)
  * @param  out_rev   Extracted firmware revision (can be NULL)
  * @retval VERIFY_OK on success, error code otherwise
  */
verify_result_t crypto_verify_image(const uint8_t *image, uint32_t total_len,
                                    uint8_t *out_major, uint8_t *out_minor,
                                    uint16_t *out_rev);

/**
  * @brief  Get human-readable string for verify result
  */
const char *crypto_verify_str(verify_result_t r);

#endif /* CRYPTO_VERIFY_H */
