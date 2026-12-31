/*
 * tpi_msg.h -- the minimal STREAMS message-block abstraction of the TPI mapping layer.
 *
 *  *** DRAFT ***  (see README.md in this directory).
 *
 * The real module maps this 1:1 onto Open Transport's mblk_t/dblk_t (VERIFIED in OpenTptModule.h: b_rptr, b_wptr,
 * b_datap->db_base, b_datap->db_lim, db_type; b_cont and b_next are the standard SVR4 members, STRONGLY SUPPORTED).
 * The dblk is flattened into the block (no reference counts: a block belongs to exactly one message chain).
 *
 * This library has NO OS dependence: it never allocates by itself.  Every block comes from tpi_mem (the module's
 * allocb/freeb, or the test allocator).  Freestanding C99, MSVC-clean (no VLAs, no bitfields, no unions).
 */
#ifndef TPI_MSG_H
#define TPI_MSG_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* message types (db_type): the SVR4 STREAMS values.  HYPOTHESIS for Open Transport: its STREAMS headers are not in the
 * project's headers (only the field names above are); OT is described as an SVR4 STREAMS implementation. */
#define TPI_M_DATA      0x00u
#define TPI_M_PROTO     0x01u
#define TPI_M_IOCTL     0x0Eu
#define TPI_M_PCPROTO   0x83u
#define TPI_M_FLUSH     0x86u
#define TPI_M_HANGUP    0x89u
#define TPI_M_ERROR     0x8Au

/* M_FLUSH first byte (SVR4) */
#define TPI_FLUSHR      0x01u
#define TPI_FLUSHW      0x02u
#define TPI_FLUSHRW     0x03u
#define TPI_FLUSHBAND   0x04u

typedef struct tpi_mblk {
    struct tpi_mblk *b_next;      /* the module's queue link; this library never follows it (it clears it on blocks it creates) */
    struct tpi_mblk *b_cont;      /* next block of the same message */
    uint8_t         *b_rptr;      /* first unread byte */
    uint8_t         *b_wptr;      /* first free byte */
    uint8_t         *db_base;     /* start of the buffer */
    uint8_t         *db_lim;      /* end of the buffer */
    uint8_t          db_type;     /* TPI_M_* */
} tpi_mblk;

/* allocator of the module.  allocb returns a block with b_rptr == b_wptr == db_base, b_next = b_cont = NULL and room for `size`
 * bytes, or NULL when there is no memory (the library then reports "retry later" and changes nothing).  freeb frees ONE block. */
typedef struct tpi_mem {
    tpi_mblk *(*allocb)(void *ctx, size_t size, uint8_t type);
    void      (*freeb)(void *ctx, tpi_mblk *mp);
    void       *ctx;
} tpi_mem;

/* bytes in one block / in the chain (all blocks) */
size_t    tpi_blklen(const tpi_mblk *mp);
size_t    tpi_msglen(const tpi_mblk *mp);
/* the control part of a message: bytes of the leading blocks of type M_PROTO / M_PCPROTO; the data part follows (M_DATA blocks) */
size_t    tpi_ctllen(const tpi_mblk *mp);
/* 1 if every block after the control part is M_DATA */
int       tpi_data_only(const tpi_mblk *mp);
/* copy up to n bytes of the chain, starting at byte offset `off` of the CONTROL part, into dst; returns bytes copied */
size_t    tpi_copy_ctl(const tpi_mblk *mp, size_t off, void *dst, size_t n);
/* copy up to n bytes of the DATA part starting at data offset `off` */
size_t    tpi_copy_data(const tpi_mblk *mp, size_t off, void *dst, size_t n);
size_t    tpi_datalen(const tpi_mblk *mp);
/* drop the first n bytes of the DATA part (frees emptied data blocks only after the control blocks; control blocks stay).
 * Used after a partial send.  Returns the new head (the head is never freed while control blocks exist). */
void      tpi_trim_data(const tpi_mem *mem, tpi_mblk **head, size_t n);

void      tpi_freemsg(const tpi_mem *mem, tpi_mblk *mp);
/* allocate one zeroed block of `size` bytes with b_wptr = b_rptr + size, or NULL */
tpi_mblk *tpi_alloc_zeroed(const tpi_mem *mem, size_t size, uint8_t type);

#ifdef __cplusplus
}
#endif
#endif /* TPI_MSG_H */
