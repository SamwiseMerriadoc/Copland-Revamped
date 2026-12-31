/*
 * arch/cc.h -- lwIP compiler / CPU port for Copland Revamped.
 *
 * Targets: PowerPC 601 big-endian, freestanding C99 (GCC); host tests on little-endian x86-64 or
 * AArch64 (GCC/Clang). Header-only compatible with MSVC (packing via __pragma, no GNU attributes).
 */
#ifndef NET_PORT_ARCH_CC_H
#define NET_PORT_ARCH_CC_H

#include <stddef.h>
#include <stdint.h>

#include "net_port.h"

/* ---- byte order ------------------------------------------------------------------------------
 * arch.h defines LITTLE_ENDIAN (1234) and BIG_ENDIAN (4321) before including this file.
 * NET_FORCE_BE: pretend big-endian on a little-endian host. That does NOT make a working stack on
 * such a host; it exists only so the big-endian branches of lwIP can be compiled (-fsyntax-only).
 * The real big-endian check is the PowerPC run under qemu-ppc-static (tests/net/lwip_host/Makefile,
 * target `be-check`).
 */
#if defined(NET_FORCE_BE)
#  define BYTE_ORDER BIG_ENDIAN
#elif defined(__BYTE_ORDER__) && defined(__ORDER_BIG_ENDIAN__) && (__BYTE_ORDER__ == __ORDER_BIG_ENDIAN__)
#  define BYTE_ORDER BIG_ENDIAN
#elif defined(__BIG_ENDIAN__) || defined(__ppc__) || defined(__powerpc__) || defined(__POWERPC__)
#  define BYTE_ORDER BIG_ENDIAN
#elif defined(__BYTE_ORDER__) && defined(__ORDER_LITTLE_ENDIAN__) && (__BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__)
#  define BYTE_ORDER LITTLE_ENDIAN
#elif defined(__LITTLE_ENDIAN__) || defined(_MSC_VER)
#  define BYTE_ORDER LITTLE_ENDIAN
#else
#  error "arch/cc.h: cannot determine byte order; define NET_FORCE_BE or add the compiler here"
#endif

/* ---- standard headers -------------------------------------------------------------------------
 * arch.h takes <stdint.h> types. ctype is never used (locale-free, no libc dependency). On a
 * freestanding build <inttypes.h> does not exist, so the printf formats are given here.
 */
#define LWIP_NO_CTYPE_H 1
#if defined(__STDC_HOSTED__) && __STDC_HOSTED__
/* arch.h includes <inttypes.h> and defines X8_F, U16_F ... */
#else
#  define LWIP_NO_INTTYPES_H 1
#  define X8_F  "02x"
#  define U16_F "u"
#  define S16_F "d"
#  define X16_F "x"
#  define U32_F "u"
#  define S32_F "d"
#  define X32_F "x"
#  define SZT_F "u"
#endif

/* ---- structure packing ------------------------------------------------------------------------- */
#if defined(_MSC_VER)
#  define PACK_STRUCT_BEGIN  __pragma(pack(push, 1))
#  define PACK_STRUCT_END    __pragma(pack(pop))
#  define PACK_STRUCT_STRUCT /* nothing: packing comes from the pragma pair */
#elif defined(__GNUC__) || defined(__clang__)
#  define PACK_STRUCT_STRUCT __attribute__((packed))
/* PACK_STRUCT_BEGIN / _END stay empty (arch.h default) */
#else
#  error "arch/cc.h: no structure packing known for this compiler"
#endif

/* ---- diagnostics ------------------------------------------------------------------------------
 * LWIP_PLATFORM_DIAG(("fmt", args)) takes a parenthesised argument list.
 * LWIP_PLATFORM_ASSERT(message) must not return.
 */
#define LWIP_PLATFORM_DIAG(x)   net_port_diag x
#define LWIP_PLATFORM_ASSERT(x) net_port_assert((x), __FILE__, __LINE__)

#endif /* NET_PORT_ARCH_CC_H */
