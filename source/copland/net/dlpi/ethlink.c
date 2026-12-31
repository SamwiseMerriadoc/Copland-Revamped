#include "ethlink.h"
#include "ns_abi.h"

#include <string.h>

static void configure(ethlink *e)
{
    if (e->configured || !e->ready[0] || !e->ready[1] || e->failed) return;
    if (memcmp(e->inst[0].mac, e->inst[1].mac, 6) != 0) { e->failed = 1; return; }       /* two instances that disagree about the address: refuse */
    if (e->ever) {                                         /* a lower stream came back after an unlink: same address or nothing; the stack already has its interface */
        if (memcmp(e->mac, e->inst[0].mac, 6) != 0) { e->failed = 1; return; }
        e->configured = 1;
        e->link_up = e->inst[0].link_up && e->inst[1].link_up;
        (void)e->env.ns_submit(e->env.ctx, NS_REQ_LINK, e->link_up ? 1u : 0u, 0, 0, 0, NULL, 0);
        return;
    }
    e->ever = 1; e->off_sent = 0;
    memcpy(e->mac, e->inst[0].mac, 6);
    e->configured = 1;
    (void)e->env.ns_submit(e->env.ctx, NS_REQ_IFACE_SET, 0, 0, 0, 0, e->mac, 6u);           /* the address ONLY: no host name, ever */
    (void)e->env.ns_submit(e->env.ctx, NS_REQ_IFACE_UP, e->dhcp ? NS_IF_DHCP : 0u, 0, 0, 0, NULL, 0);
    e->link_up = e->inst[0].link_up && e->inst[1].link_up;
    (void)e->env.ns_submit(e->env.ctx, NS_REQ_LINK, e->link_up ? 1u : 0u, 0, 0, 0, NULL, 0);
}
static void on_event(void *ctx, dlpi_evt ev, uint32_t arg, const uint8_t *mac6)
{
    ethlink *e = (ethlink *)ctx;
    int which = -1, i;
    (void)mac6;
    /* the callback context is the ethlink; the instance that fired is found by its state */
    for (i = 0; i < 2; i++) if (e->inst[i].ready_sent && !e->ready[i] && ev == DLE_READY) { which = i; break; }
    switch (ev) {
    case DLE_READY: if (which >= 0) e->ready[which] = 1; configure(e); break;
    case DLE_LINK: {
        int up = arg != 0u;
        if (up == e->link_up) break;
        e->link_up = up;
        if (e->configured) (void)e->env.ns_submit(e->env.ctx, NS_REQ_LINK, up ? 1u : 0u, 0, 0, 0, NULL, 0);
        break; }
    case DLE_FAILED: e->failed = 1; break;
    case DLE_DRIVER_CLOSED: e->link_up = 0; if (e->configured) (void)e->env.ns_submit(e->env.ctx, NS_REQ_LINK, 0, 0, 0, 0, NULL, 0); break;
    default: break;
    }
}
static void on_frame(void *ctx, const uint8_t *f, uint32_t n)
{
    ethlink *e = (ethlink *)ctx;
    if (!e->configured) { e->dropped_in++; return; }
    if (e->env.ns_submit(e->env.ctx, NS_REQ_FRAME_IN, 0, 0, 0, 0, f, n) != 0) e->dropped_in++;
}

void ethl_init(ethlink *e, const ethl_env *env, unsigned dhcp, uint32_t ppa)
{
    dlpi_cb cb;
    memset(e, 0, sizeof *e);
    e->env = *env; e->dhcp = dhcp;
    cb.on_event = on_event; cb.on_frame = on_frame; cb.ctx = e;
    dlpi_init(&e->inst[ETHL_IP], 0x0800u, ppa, 0, &cb);
    dlpi_init(&e->inst[ETHL_ARP], 0x0806u, ppa, 0, &cb);
}
int ethl_start(ethlink *e)
{
    int a = dlpi_start(&e->inst[ETHL_IP]), b = dlpi_start(&e->inst[ETHL_ARP]);
    return (a == 0 && b == 0) ? 0 : -1;
}
dlpi *ethl_inst(ethlink *e, int which) { return which == ETHL_ARP ? &e->inst[ETHL_ARP] : &e->inst[ETHL_IP]; }
int ethl_frame_out(ethlink *e, const uint8_t *f, uint32_t len)
{
    int r;
    if (f == NULL || len < 14u || len > DLPI_MAX_FRAME) { e->dropped_out++; return -2; }
    r = dlpi_send_frame(((f[12] == 0x08u && f[13] == 0x06u) ? &e->inst[ETHL_ARP] : &e->inst[ETHL_IP]), f, len);
    if (r != 0) e->dropped_out++;
    return r;
}
void ethl_close(ethlink *e) { dlpi_close(&e->inst[0]); dlpi_close(&e->inst[1]); }
int ethl_configured(const ethlink *e) { return e->configured; }
int ethl_linked(const ethlink *e) { return e->linked[0] + e->linked[1]; }

static void init_inst(ethlink *e, int i)
{
    dlpi_cb cb;
    cb.on_event = on_event; cb.on_frame = on_frame; cb.ctx = e;
    dlpi_init(&e->inst[i], i == ETHL_ARP ? 0x0806u : 0x0800u, 0, 0, &cb);
    e->ready[i] = 0;
}
static void drop_link(ethlink *e, int i)
{
    dlpi_close(&e->inst[i]);                          /* UNBIND (+DETACH) queued best effort; unsent UNITDATA dropped */
    e->linked[i] = 0; e->lower[i] = NULL; e->muxid[i] = 0; e->ready[i] = 0;
    if (e->configured) {
        e->configured = 0;                             /* a missing lower stream: the stack gets no more frames until both are back; the address stays in the stack */
        if (e->link_up) { e->link_up = 0; (void)e->env.ns_submit(e->env.ctx, NS_REQ_LINK, 0, 0, 0, 0, NULL, 0); }
    }
}
int ethl_ioctl(ethlink *e, uint32_t cmd, ethl_linkblk *lb)
{
    int i;
    if (lb == NULL) return ETHL_E_INVAL;
    if (cmd == ETHL_I_LINK) {
        if (e->closing || lb->lower == NULL || lb->index == 0u) return ETHL_E_INVAL;
        for (i = 0; i < 2; i++) if (e->linked[i] && (e->muxid[i] == lb->index || e->lower[i] == lb->lower)) return ETHL_E_INVAL;
        for (i = 0; i < 2; i++) if (!e->linked[i]) break;
        if (i == 2) return ETHL_E_BUSY;
        init_inst(e, i);
        e->linked[i] = 1; e->lower[i] = lb->lower; e->muxid[i] = lb->index;
        (void)dlpi_start(&e->inst[i]);
        return 0;
    }
    if (cmd == ETHL_I_UNLINK) {
        for (i = 0; i < 2; i++) if (e->linked[i] && e->muxid[i] == lb->index) break;
        if (i == 2) return ETHL_E_INVAL;                  /* "Mystery I_UNLINK" */
        lb->lower = e->lower[i];
        drop_link(e, i);
        return 0;
    }
    return ETHL_E_INVAL;                                  /* I_PLINK, I_PUNLINK and everything else */
}
/* A link is about to go away (the stream head sends I_UNLINK for each lower stream BEFORE the control stream's close reaches the module: live net21 d1, round 15) while the
 * stack is configured: the lease is released NOW, once, while the lower streams still carry frames; the caller passes the stack's frames down before it drops the link.
 * A lower stream that comes back later starts a fresh IFACE_SET / IFACE_UP (the lease is gone). */
void ethl_going_down(ethlink *e, uint32_t muxid)
{
    int i, known = 0;
    for (i = 0; i < 2; i++) if (e->linked[i] && e->muxid[i] == muxid) known = 1;
    if (!known || e->closing || !e->configured || e->off_sent) return;
    e->off_sent = 1; e->ever = 0;
    (void)e->env.ns_submit(e->env.ctx, NS_REQ_IFACE_DOWN, 1u, 0, 0, 0, NULL, 0);
}
int ethl_release_now(ethlink *e, unsigned release)           /* 1 = IFACE_DOWN was sent now, 0 = nothing sent (not configured, closing) */
{
    if (e->closing || !e->configured) return 0;
    if (e->off_sent) return 1;                                  /* done before: the release has gone */
    e->off_sent = 1; e->ever = 0;
    (void)e->env.ns_submit(e->env.ctx, NS_REQ_IFACE_DOWN, release ? 1u : 0u, 0, 0, 0, NULL, 0);
    return 1;
}
void ethl_control_closed(ethlink *e)
{
    if (e->closing) return;
    e->closing = 1;
    if (e->configured && !e->off_sent) { e->off_sent = 1; (void)e->env.ns_submit(e->env.ctx, NS_REQ_IFACE_DOWN, 1u, 0, 0, 0, NULL, 0); }   /* DHCPRELEASE if a lease is held */
}
void ethl_finish(ethlink *e)
{
    int i;
    e->closing = 1;
    for (i = 0; i < 2; i++) if (e->linked[i]) drop_link(e, i);
    e->configured = 0;
}
void ethl_lower_hangup(ethlink *e, uint32_t muxid)
{
    int i;
    for (i = 0; i < 2; i++) if (e->linked[i] && e->muxid[i] == muxid) { dlpi_hangup(&e->inst[i]); e->ready[i] = 0; }
}
