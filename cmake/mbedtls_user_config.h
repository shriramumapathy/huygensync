/* Mbed TLS as HuygenSync builds it (MBEDTLS_USER_CONFIG_FILE, applied after the default configuration).
 * - No self tests: they keep unsynchronised global counters that two TLS threads would race on.
 * - Its own locking (pthreads): the PSA key store is shared by every TLS session and certificate. */
#undef MBEDTLS_SELF_TEST
#define MBEDTLS_THREADING_C
#define MBEDTLS_THREADING_PTHREAD
