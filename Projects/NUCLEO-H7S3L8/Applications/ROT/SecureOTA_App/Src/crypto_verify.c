/**
  ******************************************************************************
  * @file    crypto_verify.c
  * @brief   MCUboot image verification: SHA-256 (HW HASH) + ECDSA-P256
  *
  *          Verifies incoming firmware images match the MCUboot format:
  *          [Header 0x400] [Payload] [TLV: SHA256 + ECDSA sig]
  *
  *          SHA-256 computed via STM32 HASH peripheral (hardware accelerated).
  *          ECDSA-P256 verified via mbed-crypto with embedded public key.
  ******************************************************************************
  */

#include "crypto_verify.h"
#include "mcuboot_image.h"
#include "stm32h7rsxx_hal.h"
#include <string.h>
#include <stdio.h>

/* mbed-crypto headers */
#include "mbedtls/ecdsa.h"
#include "mbedtls/ecp.h"
#include "mbedtls/bignum.h"
#include "mbedtls/asn1.h"
#include "mbedtls/platform.h"
#include "mbedtls/memory_buffer_alloc.h"

/* ---- Embedded ECDSA-P256 public key (from OEMiROT_Authentication.pem) ---- */
static const uint8_t ecdsa_pub_key_x[32] = {
  0xeb, 0x8f, 0x0e, 0xd7, 0x62, 0xb8, 0x97, 0xde,
  0x46, 0x1c, 0xaa, 0x25, 0xb3, 0xe9, 0x02, 0x8a,
  0xf1, 0x0a, 0x3b, 0x86, 0x2b, 0xc7, 0xdf, 0x8e,
  0xd3, 0x72, 0xe6, 0x6c, 0xe5, 0xc6, 0x9a, 0xba
};

static const uint8_t ecdsa_pub_key_y[32] = {
  0x51, 0x8e, 0x32, 0x4e, 0xb2, 0xdd, 0xfb, 0xac,
  0xeb, 0x71, 0xaf, 0x9f, 0x0c, 0xff, 0x2b, 0xaf,
  0x24, 0x72, 0x56, 0x92, 0xea, 0xc4, 0x14, 0xb2,
  0x3b, 0xc6, 0x0b, 0xed, 0xa5, 0x25, 0x7b, 0x5d
};

/* mbed-crypto heap (8KB should be enough for one ECDSA verify) */
static uint8_t mbedtls_heap[8192];

/* HASH peripheral handle */
static HASH_HandleTypeDef hhash;

/* ---- Platform hooks for mbed-crypto ---- */
static void my_exit(int status) { (void)status; while(1); }
static int  my_printf(const char *fmt, ...) { (void)fmt; return 0; }
static int  my_snprintf(char *buf, size_t n, const char *fmt, ...) {
  (void)buf; (void)n; (void)fmt; return 0;
}

void crypto_init(void)
{
  /* Setup mbed-crypto platform */
  mbedtls_platform_set_exit(my_exit);
  mbedtls_platform_set_printf(my_printf);
  mbedtls_platform_set_snprintf(my_snprintf);
  mbedtls_memory_buffer_alloc_init(mbedtls_heap, sizeof(mbedtls_heap));

  /* Enable HASH peripheral clock */
  __HAL_RCC_HASH_CLK_ENABLE();

  /* Initialize HASH peripheral */
  hhash.Instance = HASH;
  hhash.Init.DataType = HASH_BYTE_SWAP;   /* byte-oriented data needs byte swap */
  hhash.Init.Algorithm = HASH_ALGOSELECTION_SHA256;
  if (HAL_HASH_Init(&hhash) != HAL_OK)
  {
    printf("[CRYPTO] Error: HASH peripheral init failed\r\n");
  }
  else
  {
    printf("[CRYPTO] SHA-256 (HW) + ECDSA-P256 engine ready\r\n");
  }
}

/**
  * @brief Compute SHA-256 using STM32 HASH hardware peripheral
  */
static int hw_sha256(const uint8_t *data, uint32_t len, uint8_t out[32])
{
  if (HAL_HASH_Start(&hhash, (uint8_t *)data, len, out, 1000) != HAL_OK)
  {
    return -1;
  }
  return 0;
}

/**
  * @brief  Find a TLV entry in the MCUboot image
  */
static const uint8_t *find_tlv(const uint8_t *image, uint32_t total_len,
                                const struct image_header *hdr,
                                uint16_t type, uint16_t *out_len)
{
  uint32_t tlv_off = hdr->ih_hdr_size + hdr->ih_img_size;
  if (tlv_off + sizeof(struct image_tlv_info) > total_len)
    return NULL;

  /* Skip protected TLV area if present */
  if (hdr->ih_protect_tlv_size > 0)
    tlv_off += hdr->ih_protect_tlv_size;

  const struct image_tlv_info *info = (const struct image_tlv_info *)(image + tlv_off);
  if (info->it_magic != IMAGE_TLV_INFO_MAGIC)
    return NULL;

  uint32_t tlv_end = tlv_off + info->it_tlv_tot;
  if (tlv_end > total_len)
    tlv_end = total_len;

  uint32_t pos = tlv_off + sizeof(struct image_tlv_info);
  while (pos + sizeof(struct image_tlv) <= tlv_end)
  {
    const struct image_tlv *tlv = (const struct image_tlv *)(image + pos);
    if (pos + sizeof(struct image_tlv) + tlv->it_len > tlv_end)
      break;
    if (tlv->it_type == type)
    {
      if (out_len) *out_len = tlv->it_len;
      return image + pos + sizeof(struct image_tlv);
    }
    pos += sizeof(struct image_tlv) + tlv->it_len;
  }
  return NULL;
}

/**
  * @brief  Verify ECDSA-P256 signature using mbed-crypto
  */
static int verify_ecdsa_p256(const uint8_t *hash, size_t hash_len,
                              const uint8_t *sig, size_t sig_len)
{
  int ret;
  mbedtls_ecdsa_context ctx;
  mbedtls_ecdsa_init(&ctx);

  /* Load P-256 curve */
  ret = mbedtls_ecp_group_load(&ctx.grp, MBEDTLS_ECP_DP_SECP256R1);
  if (ret != 0) goto cleanup;

  /* Load public key point Q = (X, Y) */
  ret = mbedtls_mpi_read_binary(&ctx.Q.X, ecdsa_pub_key_x, 32);
  if (ret != 0) goto cleanup;
  ret = mbedtls_mpi_read_binary(&ctx.Q.Y, ecdsa_pub_key_y, 32);
  if (ret != 0) goto cleanup;
  ret = mbedtls_mpi_lset(&ctx.Q.Z, 1);
  if (ret != 0) goto cleanup;

  /* Verify: the signature is ASN.1 DER encoded (r, s) */
  ret = mbedtls_ecdsa_read_signature(&ctx, hash, hash_len, sig, sig_len);

cleanup:
  mbedtls_ecdsa_free(&ctx);
  return ret;
}

verify_result_t crypto_verify_image(const uint8_t *image, uint32_t total_len,
                                    uint8_t *out_major, uint8_t *out_minor,
                                    uint16_t *out_rev)
{
  /* 1. Parse MCUboot header */
  if (total_len < sizeof(struct image_header))
    return VERIFY_BAD_HEADER;

  const struct image_header *hdr = (const struct image_header *)image;

  if (hdr->ih_magic != IMAGE_MAGIC)
    return VERIFY_BAD_MAGIC;

  if (hdr->ih_hdr_size + hdr->ih_img_size > total_len)
    return VERIFY_BAD_HEADER;

  /* Extract version */
  if (out_major) *out_major = hdr->ih_ver.iv_major;
  if (out_minor) *out_minor = hdr->ih_ver.iv_minor;
  if (out_rev)   *out_rev   = hdr->ih_ver.iv_revision;

  printf("[CRYPTO] Image version: %u.%u.%u\r\n",
         hdr->ih_ver.iv_major, hdr->ih_ver.iv_minor, hdr->ih_ver.iv_revision);

  /* 2. Find SHA-256 TLV */
  uint16_t sha_len = 0;
  const uint8_t *sha_tlv = find_tlv(image, total_len, hdr, IMAGE_TLV_SHA256, &sha_len);
  if (sha_tlv == NULL || sha_len != 32)
    return VERIFY_NO_SHA256_TLV;

  /* 3. Compute SHA-256 of header + payload using HW HASH */
  uint32_t hash_input_len = hdr->ih_hdr_size + hdr->ih_img_size;
  /* Also include protected TLVs in hash if present */
  if (hdr->ih_protect_tlv_size > 0)
    hash_input_len += hdr->ih_protect_tlv_size;

  uint8_t computed_hash[32];
  printf("[TIMING] sha256_start_tick=%lu\r\n", (unsigned long)HAL_GetTick());
  if (hw_sha256(image, hash_input_len, computed_hash) != 0)
    return VERIFY_CRYPTO_ERROR;
  printf("[TIMING] sha256_done_tick=%lu\r\n", (unsigned long)HAL_GetTick());

  /* 4. Compare hashes */
  if (memcmp(computed_hash, sha_tlv, 32) != 0)
  {
    printf("[CRYPTO] SHA-256 MISMATCH!\r\n");
    printf("[CRYPTO]   Expected: ");
    for (int i = 0; i < 32; i++) printf("%02x", sha_tlv[i]);
    printf("\r\n[CRYPTO]   Computed: ");
    for (int i = 0; i < 32; i++) printf("%02x", computed_hash[i]);
    printf("\r\n");
    return VERIFY_SHA256_MISMATCH;
  }
  printf("[CRYPTO] SHA-256 hash OK\r\n");

  /* 5. Find ECDSA-P256 signature TLV */
  uint16_t sig_len = 0;
  const uint8_t *sig_tlv = find_tlv(image, total_len, hdr, IMAGE_TLV_ECDSA256, &sig_len);
  if (sig_tlv == NULL || sig_len == 0)
    return VERIFY_NO_ECDSA_TLV;

  /* 6. Verify ECDSA-P256 signature */
  printf("[TIMING] ecdsa_start_tick=%lu\r\n", (unsigned long)HAL_GetTick());
  if (verify_ecdsa_p256(computed_hash, 32, sig_tlv, sig_len) != 0)
  {
    printf("[CRYPTO] ECDSA-P256 signature INVALID!\r\n");
    return VERIFY_ECDSA_FAIL;
  }

  printf("[TIMING] ecdsa_done_tick=%lu\r\n", (unsigned long)HAL_GetTick());
  printf("[CRYPTO] ECDSA-P256 signature VALID\r\n");
  return VERIFY_OK;
}

const char *crypto_verify_str(verify_result_t r)
{
  switch (r) {
    case VERIFY_OK:              return "OK";
    case VERIFY_BAD_MAGIC:       return "BAD_MAGIC";
    case VERIFY_BAD_HEADER:      return "BAD_HEADER";
    case VERIFY_NO_SHA256_TLV:   return "NO_SHA256_TLV";
    case VERIFY_SHA256_MISMATCH: return "SHA256_MISMATCH";
    case VERIFY_NO_ECDSA_TLV:    return "NO_ECDSA_TLV";
    case VERIFY_ECDSA_FAIL:      return "ECDSA_FAIL";
    case VERIFY_CRYPTO_ERROR:    return "CRYPTO_ERROR";
    default:                     return "UNKNOWN";
  }
}
