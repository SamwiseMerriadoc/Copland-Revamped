/* real_driver.h -- what the 7500's Ethernet driver (EthernetPCIBuiltIn, "EnetGCMace") requires of a DL_BIND_REQ. TEST CODE, C99.
 * VERIFIED by disassembly (a disassembly of the driver, BindTheStream 0x5eb4, ClassifyPacketType 0x6f30) and LIVE (net18 c1, 2026-12-25: DL_ERROR_ACK
 * 00000005 00000001 00000007 00000000 = DL_BIND_REQ refused with DL_UNSUPPORTED for a request whose service mode was a 32-bit 2):
 *   - dl_bind_req_t is {ulong dl_primitive; ulong dl_sap; ulong dl_max_conind; ushort dl_service_mode; ushort dl_conn_mgmt; ulong dl_xidtest_flg} = 20 bytes
 *     (NOT the SVR4 layout with two 32-bit fields): the driver reads a HALFWORD at offset 12 and wants 2 (DL_CLDLS), else DL_ERROR_ACK(DL_BIND_REQ, DL_UNSUPPORTED = 7);
 *   - the stream must be unbound (else DL_OUTSTATE 3), the SAP is the low 16 bits of dl_sap; below 254 an odd SAP is DL_BADADDR (1); SAPs 256..1500 are DL_BADADDR
 *     (class 5); >= 1501 is an Ethernet II type (class 0: 0x0800, 0x0806 are fine); 0xAA = SNAP, 0xFF with 0xFF = raw 802.3.
 * Native byte order (the host tests are little endian, the PowerPC is big endian: a halfword at offset 12 is read natively on both). */
#ifndef REAL_DRIVER_H
#define REAL_DRIVER_H
#include <stdint.h>
/* 0 = the real driver would accept this DL_BIND_REQ; else the DL_errno it answers with */
static unsigned real_bind_errno(const uint8_t *ctl, uint32_t len)
{
    uint16_t mode, sap;
    uint32_t w1;
    if (len != 20u) return 7u;                 /* the driver does not check the length; Apple's own bind (TADEV8022) sends exactly 20 bytes, and so must we (this also catches the old 24-byte SVR4 layout on a little-endian host, where the halfword at 12 happens to read 2) */
    { unsigned char *q = (unsigned char *)&w1; q[0] = ctl[4]; q[1] = ctl[5]; q[2] = ctl[6]; q[3] = ctl[7]; }
    sap = (uint16_t)w1;
    { unsigned char *q = (unsigned char *)&mode; q[0] = ctl[12]; q[1] = ctl[13]; }
    if (mode != 2u) return 7u;
    { uint32_t mc; unsigned char *q = (unsigned char *)&mc; q[0] = ctl[8]; q[1] = ctl[9]; q[2] = ctl[10]; q[3] = ctl[11]; if (mc != 0u) return 7u; }   /* the 7100's drv_pdm (0x79c-0x7d4): halfword 2 AND max_conind == 0, else DL_UNSUPPORTED */
    if (sap < 254u && (sap & 1u)) return 1u;
    if (sap > 255u && sap < 1501u) return 1u;
    return 0u;
}
#endif
