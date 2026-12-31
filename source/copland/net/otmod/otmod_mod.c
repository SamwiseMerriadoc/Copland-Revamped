/*
 * otmod_mod.c -- the STREAMS module descriptor of OTModl$tcp / OTModl$udp / OTModl$rawip / OTModl$dnr (one source, four builds: -DOTMOD_IS_TCP,
 * -DOTMOD_IS_UDP, -DOTMOD_IS_RAWIP, -DOTMOD_IS_DNR).  The contract (what the OT loader reads) is design note MODULE_CONTRACT:
 *   GetOTInstallInfo() / GetOT<name>InstallInfo() -> &gInfo = { &gStreamtab, kOTModIsDriver (1), SQLVL_MODULE (3), NULL, 0, 0 }
 *   streamtab = { rdinit, wrinit, NULL, NULL }; rdinit = { rput, rsrv, open, close, NULL, minfo, NULL }; wrinit = { wput, wsrv, NULL.. minfo }
 * exactly the shape of OTModl$nettest (which OT loaded and ran in rounds 4-7) plus the two service procedures.
 */
#include <stddef.h>
#include <stdint.h>

#include "otmod.h"

#pragma GCC optimize("no-jump-tables")

#if defined(OTMOD_IS_TCP)
#define MOD_KIND   OTM_KIND_TCP
#define MOD_NAME   "tcp"
#define MOD_ID     0x7463u
#define MOD_GETNAMED GetOTtcpInstallInfo
#elif defined(OTMOD_IS_UDP)
#define MOD_KIND   OTM_KIND_UDP
#define MOD_NAME   "udp"
#define MOD_ID     0x7564u
#define MOD_GETNAMED GetOTudpInstallInfo
#elif defined(OTMOD_IS_RAWIP)
#define MOD_KIND   OTM_KIND_RAWIP
#define MOD_NAME   "rawip"
#define MOD_ID     0x7277u
#define MOD_GETNAMED GetOTrawipInstallInfo
#elif defined(OTMOD_IS_DNR)
#define MOD_KIND   OTM_KIND_DNR
#define MOD_NAME   "dnr"
#define MOD_ID     0x646Eu
#define MOD_GETNAMED GetOTdnrInstallInfo
#else
#error "define OTMOD_IS_TCP, OTMOD_IS_UDP, OTMOD_IS_RAWIP or OTMOD_IS_DNR"
#endif

typedef struct module_info {
    uint16_t mi_idnum;
    const char *mi_idname;
    int32_t mi_minpsz, mi_maxpsz;
    uint32_t mi_hiwat, mi_lowat;
} module_info_t;

typedef struct qinit {
    int (*qi_putp)(queue_t *, mblk_t *);
    int (*qi_srvp)(queue_t *);
    int (*qi_qopen)(queue_t *, uint32_t *, int, int, void *);
    int (*qi_qclose)(queue_t *, int, void *);
    void *qi_qadmin;
    module_info_t *qi_minfo;
    void *qi_mstat;
} qinit_t;

typedef struct streamtab {
    qinit_t *st_rdinit, *st_wrinit, *st_muxrinit, *st_muxwinit;
} streamtab_t;

typedef struct install_info {
    streamtab_t *install_str;
    uint32_t install_flags;
    uint32_t install_sqlvl;
    char *install_buddy;
    long ref_load;
    uint32_t ref_count;
} install_info_t;

enum { kOTModIsDriver = 1, SQLVL_MODULE = 3 };

static int m_open(queue_t *q, uint32_t *devp, int oflag, int sflag, void *cred) { return otm_open(MOD_KIND, q, devp, oflag, sflag, cred); }
static int m_close(queue_t *q, int flag, void *cred) { return otm_close(q, flag, cred); }
static int m_rput(queue_t *q, mblk_t *mp) { return otm_rput(q, mp); }
static int m_rsrv(queue_t *q) { return otm_rsrv(q); }
static int m_wput(queue_t *q, mblk_t *mp) { return otm_wput(q, mp); }
static int m_wsrv(queue_t *q) { return otm_wsrv(q); }
static int m_lrput(queue_t *q, mblk_t *mp) { return otm_lrput(q, mp); }
static int m_lrsrv(queue_t *q) { return otm_lrsrv(q); }
static int m_lwsrv(queue_t *q) { return otm_lwsrv(q); }

/* hiwat/lowat: 16 KB / 4 KB per queue (a TIDU is 1460 B for tcp) */
static module_info_t gMinfo = { MOD_ID, MOD_NAME, 0, -1, 0x4000u, 0x1000u };
static qinit_t gRinit = { m_rput, m_rsrv, m_open, m_close, NULL, &gMinfo, NULL };
static qinit_t gWinit = { m_wput, m_wsrv, NULL, NULL, NULL, &gMinfo, NULL };
/* lower (mux) queues for the streams the control stream links with I_LINK: ASSUMPTION that OT honours st_muxrinit / st_muxwinit for a module (UNKNOWN until a live run) */
static qinit_t gLRinit = { m_lrput, m_lrsrv, NULL, NULL, NULL, &gMinfo, NULL };
static qinit_t gLWinit = { NULL, m_lwsrv, NULL, NULL, NULL, &gMinfo, NULL };
static streamtab_t gStreamtab = { &gRinit, &gWinit, &gLRinit, &gLWinit };
static install_info_t gInfo = { &gStreamtab, kOTModIsDriver, SQLVL_MODULE, NULL, 0, 0 };

install_info_t *GetOTInstallInfo(void);
install_info_t *MOD_GETNAMED(void);
int InitStreamModule(void *cookie);
void TerminateStreamModule(void *cookie);

install_info_t *GetOTInstallInfo(void)
{
    otm_note_load(MOD_NAME);
    return &gInfo;
}

install_info_t *MOD_GETNAMED(void)
{
    otm_note_load(MOD_NAME);
    return &gInfo;
}

int InitStreamModule(void *cookie)
{
    (void)cookie;
    return otm_init_module(MOD_NAME);
}

void TerminateStreamModule(void *cookie)
{
    (void)cookie;
    otm_term_module(MOD_NAME);
}
