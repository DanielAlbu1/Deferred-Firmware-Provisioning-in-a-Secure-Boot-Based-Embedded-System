/**
  ******************************************************************************
  * @file    mbedtls_user_config.h
  * @brief   Minimal mbed-crypto configuration for ECDSA-P256 verify only
  ******************************************************************************
  */
#ifndef MBEDTLS_USER_CONFIG_H
#define MBEDTLS_USER_CONFIG_H

/* System */
#define MBEDTLS_HAVE_ASM
#define MBEDTLS_PLATFORM_C
#define MBEDTLS_PLATFORM_MEMORY
#define MBEDTLS_MEMORY_BUFFER_ALLOC_C

/* No stdio */
#define MBEDTLS_PLATFORM_NO_STD_FUNCTIONS
#define MBEDTLS_PLATFORM_EXIT_ALT
#define MBEDTLS_PLATFORM_PRINTF_ALT
#define MBEDTLS_PLATFORM_SNPRINTF_ALT

/* ECDSA P-256 verify */
#define MBEDTLS_ECP_C
#define MBEDTLS_ECP_DP_SECP256R1_ENABLED
#define MBEDTLS_ECP_NIST_OPTIM
#define MBEDTLS_ECDSA_C
#define MBEDTLS_BIGNUM_C
#define MBEDTLS_ASN1_PARSE_C
#define MBEDTLS_ASN1_WRITE_C

/* SHA-256 (software fallback, we prefer HW HASH but mbedtls needs it) */
#define MBEDTLS_SHA256_C
#define MBEDTLS_MD_C

/* mbedtls >3.6 compatibility */
#define MBEDTLS_ALLOW_PRIVATE_ACCESS

#endif /* MBEDTLS_USER_CONFIG_H */
