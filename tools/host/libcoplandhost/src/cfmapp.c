/* cfmapp.c — see cfmapp.h (moved out of mkcfmapp.c; same bytes). */
#include "coplandhost/cfmapp.h"
#include "coplandhost/rsrc.h"

#include <string.h>

/* cfrg header (after the 32-byte resource header) and member prefix, as in make_cfm_app.py */
static const uint8_t CFRG_HEADER[32] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0,
                                        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1};
static const uint8_t CFRG_MEMBER_PREFIX[40] = {
    'p', 'w', 'p', 'c', 0, 0, 0, 0,          /* architecture, reservedA/B, updateLevel */
    0, 0, 0, 0, 0, 0, 0, 0,                  /* currentVersion, oldDefVersion */
    0, 1, 0, 0, 0, 0, 1, 1,                  /* appStackSize 64 KiB, appSubdirID 0, usage 1, where 1 */
    0, 0, 0, 0, 0, 0, 0, 0,                  /* offset 0, length 0 (whole fork) */
    0, 0, 0, 0, 0, 0, 0, 0};                 /* uWhere1, uWhere2, extensionCount 0 */

static void cfrg_resource(const char *name, int library, ch_buf *out)
{
    size_t nlen = strlen(name);
    size_t size = sizeof CFRG_MEMBER_PREFIX + 2 + 1 + nlen;
    size += (4 - size % 4) % 4;
    uint8_t member[sizeof CFRG_MEMBER_PREFIX];
    memcpy(member, CFRG_MEMBER_PREFIX, sizeof member);
    if (library) {
        memset(member + 16, 0, 4);              /* uUsage1: no application stack size */
        member[22] = 0;                         /* usage 0: kImportLibraryCFrag */
    }
    ch_buf_init(out);
    ch_buf_put(out, CFRG_HEADER, sizeof CFRG_HEADER);
    ch_buf_put(out, member, sizeof member);
    ch_buf_u16(out, (uint16_t)size);
    ch_buf_u8(out, (uint8_t)nlen);
    ch_buf_put(out, name, nlen);
    ch_buf_zero(out, size - (sizeof CFRG_MEMBER_PREFIX + 2 + 1 + nlen));
}

void ch_cfmapp_rsrc(const char *name, int library, uint32_t size_kb, uint16_t size_flags, ch_buf *rsrc)
{
    ch_buf cfrg, size;
    cfrg_resource(name, library, &cfrg);
    ch_buf_init(&size);
    uint32_t bytes = size_kb * 1024u;
    ch_buf_u16(&size, size_flags);
    ch_buf_u32(&size, bytes);
    ch_buf_u32(&size, bytes);
    ch_resource res[2] = {{{'c', 'f', 'r', 'g'}, 0, cfrg.p, cfrg.len}, {{'S', 'I', 'Z', 'E'}, -1, size.p, size.len}};
    ch_rsrc_build(res, library ? 1 : 2, rsrc);        /* a library has no SIZE resource */
    ch_buf_free(&cfrg);
    ch_buf_free(&size);
}
