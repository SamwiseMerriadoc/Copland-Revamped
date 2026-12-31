/* net_siphash.h -- SipHash-2-4 (Aumasson/Bernstein, 2012), written for this project from the
 * published algorithm description. C99, byte-order independent, no tables, no libc.
 * The algorithm is public; this file is project code under the repository licence. */
#ifndef NET_SIPHASH_H
#define NET_SIPHASH_H
#include <stddef.h>
#include <stdint.h>
/* 64-bit MAC/PRF of `len` bytes under a 128-bit key. */
uint64_t net_siphash24(const uint8_t key[16], const void *data, size_t len);
#endif
