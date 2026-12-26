/* cfmapp.c — see cfmapp.h (moved out of mkcfmapp.c; same bytes). */
#include "coplandhost/cfmapp.h"
#include "coplandhost/pef.h"
#include "coplandhost/rsrc.h"

#include <stdlib.h>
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

void ch_cfmapp_rsrc_with(const char *name, int library, uint32_t size_kb, uint16_t size_flags,
                         const ch_resource *extra, size_t n, ch_buf *rsrc)
{
    static const ch_resource own[2] = {{{'c', 'f', 'r', 'g'}, 0, NULL, 0}, {{'S', 'I', 'Z', 'E'}, -1, NULL, 0}};
    ch_buf base;
    ch_cfmapp_rsrc(name, library, size_kb, size_flags, &base);
    ch_resource *res = (ch_resource *)ch_xmalloc((n + 2) * sizeof *res);
    size_t count = 0;
    for (int i = 0; i < 2; i++) { /* a library has no 'SIZE' */
        ch_resource r = own[i];
        if (ch_rsrc_get(base.p, base.len, r.type, r.id, &r.data, &r.len) == 1)
            res[count++] = r;
    }
    if (n)
        memcpy(res + count, extra, n * sizeof *res);
    ch_rsrc_build(res, count + n, rsrc);
    free(res);
    ch_buf_free(&base);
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

void ch_cfmapp_server_rsrc(const char *name, const ch_server_info *server, ch_buf *rsrc)
{
    ch_buf cfrg, srvr;
    cfrg_resource(name, 1, &cfrg);
    ch_buf_init(&srvr);
    size_t nlen = strlen(server->server_name);
    ch_buf_u32(&srvr, server->options);
    ch_buf_put(&srvr, server->task_name, 4);
    ch_buf_u32(&srvr, server->task_options);
    ch_buf_u32(&srvr, server->stack_size);
    ch_buf_u8(&srvr, (uint8_t)nlen);
    ch_buf_put(&srvr, server->server_name, nlen);
    ch_resource res[2] = {{{'c', 'f', 'r', 'g'}, 0, cfrg.p, cfrg.len}, {{'s', 'r', 'v', 'r'}, 0, srvr.p, srvr.len}};
    ch_rsrc_build(res, 2, rsrc);
    ch_buf_free(&cfrg);
    ch_buf_free(&srvr);
}

int ch_cfmapp_answers_quit(const uint8_t *data, size_t data_len, const uint8_t *rsrc, size_t rsrc_len)
{
    const uint8_t *size = NULL;
    size_t size_len = 0;
    ch_pef_linkage linkage;
    char err[128];
    uint32_t i;
    int installs = 0, processes = 0;
    unsigned flags;

    if (!rsrc || ch_rsrc_get(rsrc, rsrc_len, "SIZE", -1, &size, &size_len) != 1 || size_len < 2)
        return 1;
    flags = (unsigned)(size[0] << 8 | size[1]);
    if (!(flags & 0x0040u) || (flags & 0x0400u)) /* isHighLevelEventAware, onlyBackground */
        return 1;
    if (data_len < 8 || memcmp(data, "Joy!peff", 8) != 0)
        return 1;
    if (ch_pef_linkage_read(data, data_len, &linkage, err, sizeof err) != 0)
        return 0;
    for (i = 0; i < linkage.n_imps; i++) {
        installs |= strcmp(linkage.imps[i].name, "AEInstallEventHandler") == 0;
        processes |= strcmp(linkage.imps[i].name, "AEProcessAppleEvent") == 0;
    }
    ch_pef_linkage_free(&linkage);
    return installs && processes;
}
