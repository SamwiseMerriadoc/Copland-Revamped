/*
 * ohci_core.c: OpenHCI 1.0a host controller core. Written from the published OpenHCI 1.0a and USB
 * specifications; "OHCI n.n" in a comment is a section of the former. See ohci_core.h for memory use and
 * the calling rules.
 *
 * Method, in short:
 *   - one endpoint descriptor (ED) per open endpoint, each with an empty tail transfer descriptor (TD);
 *     appending fills the tail and makes a new one (OHCI 5.2.8);
 *   - the done queue is read newest first and handled oldest first (OHCI 5.2.9);
 *   - an ED is changed by software only while the card cannot be using it: skipped (K) and a frame
 *     boundary passed, or halted by the card (OHCI 4.2.3, 5.2.7.1.3, 5.2.8.4);
 *   - nothing here calls the C library.
 *
 * Registers and descriptors were checked against the text of OpenHCI 1.0a on 2026-12-23.
 */
#include "ohci_core.h"

/* DMA block layout */
#define DMA_HCCA        0u
#define DMA_ED          256u
#define DMA_TD          1024u
#define DMA_SETUP       3072u
#define HCCA_DONE_HEAD  0x84u

#define CTL_CBSR_4_1    0x00000003u
#define CTL_PLE         0x00000004u
#define CTL_CLE         0x00000010u
#define CTL_BLE         0x00000020u
#define CTL_HCFS        0x000000C0u
#define CTL_RESET       0x00000000u
#define CTL_RESUME      0x00000040u
#define CTL_OPERATIONAL 0x00000080u
#define CTL_IR          0x00000100u
/* RemoteWakeupConnected (the firmware's) and the reserved bits: written back as found (OHCI 7, 7.1.2) */
#define CTL_KEEP        0xFFFFFA00u

#define CMD_HCR         0x00000001u
#define CMD_CLF         0x00000002u
#define CMD_BLF         0x00000004u
#define CMD_OCR         0x00000008u

#define INT_SO          0x00000001u
#define INT_WDH         0x00000002u
#define INT_SF          0x00000004u
#define INT_RD          0x00000008u
#define INT_UE          0x00000010u
#define INT_FNO         0x00000020u
#define INT_RHSC        0x00000040u
#define INT_MIE         0x80000000u
/* set and clear registers take 0 in reserved bits (OHCI 7); bit 30 is OwnershipChange (7.1.4, 7.1.5) */
#define INT_DEFINED     0x4000007Fu

#define FM_FIT          0x80000000u
#define FM_RESERVED     0x0000C000u

#define ED_K            0x00004000u
#define ED_S            0x00002000u
#define ED_HEAD_H       0x00000001u
#define ED_HEAD_C       0x00000002u
#define PTR_MASK        0xFFFFFFF0u

#define TD_R            0x00040000u
#define TD_DP_SETUP     0u
#define TD_DP_OUT       1u
#define TD_DP_IN        2u
#define TD_T_CARRY      0u          /* data toggle from the ED */
#define TD_T_DATA0      2u
#define TD_T_DATA1      3u
#define TD_CC_UNUSED    0xF0000000u

#define CC_NONE         0u
#define CC_STALL        4u
#define CC_NOT_RESPONDING 5u
#define CC_OVERRUN      8u
#define CC_UNDERRUN     9u

#define SLOT_NONE       0xFFu
#define TD_FREE         0u
#define TD_USED         1u
#define TD_TAIL         2u
#define TD_ORPHAN       3u          /* cancelled, but still in the card's done queue */
#define TDF_LAST        1u
#define TDF_DATA        2u          /* counts towards request->actual */
#define TDF_CARRY       4u          /* built with the toggle taken from the ED */

#define EP_OPEN         1u
#define EP_CLOSING      2u

#define REQ_IDLE        0u
#define REQ_PENDING     1u
#define REQ_COMPLETING  2u

#define CONTROL_DATA_MAX 4096u      /* always fits one TD: two pages (OHCI 4.3) */

/* ---- memory the card sees: little-endian, whatever the CPU is ------------------------------------- */
static uint32_t swap_le32(uint32_t value)
{
    union { uint32_t word; uint8_t byte[4]; } u;
    u.byte[0] = (uint8_t)(value & 0xFFu);
    u.byte[1] = (uint8_t)((value >> 8) & 0xFFu);
    u.byte[2] = (uint8_t)((value >> 16) & 0xFFu);
    u.byte[3] = (uint8_t)((value >> 24) & 0xFFu);
    return u.word;
}

static uint32_t load_le32(uint32_t word)
{
    union { uint32_t word; uint8_t byte[4]; } u;
    u.word = word;
    return (uint32_t)u.byte[0] | ((uint32_t)u.byte[1] << 8) | ((uint32_t)u.byte[2] << 16)
         | ((uint32_t)u.byte[3] << 24);
}

/* One 32-bit access: the card may read the same word at any time. */
static uint32_t dma_get(const ohci *hc, uint32_t offset)
{
    return load_le32(*(const volatile uint32_t *)(const void *)(hc->dma + offset));
}

static void dma_set(ohci *hc, uint32_t offset, uint32_t value)
{
    *(volatile uint32_t *)(void *)(hc->dma + offset) = swap_le32(value);
}

static void sync_card(ohci *hc, uint32_t offset, uint32_t length)
{
    hc->platform.sync(hc->platform.context, hc->dma + offset, length, OHCI_SYNC_FOR_CARD);
}

static void sync_cpu(ohci *hc, uint32_t offset, uint32_t length)
{
    hc->platform.sync(hc->platform.context, hc->dma + offset, length, OHCI_SYNC_FOR_CPU);
}

static uint32_t reg_read(const ohci *hc, uint32_t offset)
{
    return hc->platform.read32(hc->platform.context, offset);
}

static void reg_write(ohci *hc, uint32_t offset, uint32_t value)
{
    hc->platform.write32(hc->platform.context, offset, value);
}

static void delay_ms(ohci *hc, uint32_t ms)
{
    while (ms > 0u) {
        hc->platform.delay_us(hc->platform.context, 1000u);
        ms--;
    }
}

static uint32_t ed_offset(uint32_t index) { return DMA_ED + 16u * index; }
static uint32_t td_offset(uint32_t slot) { return DMA_TD + 16u * slot; }
static uint32_t ed_bus(const ohci *hc, uint32_t index) { return hc->dma_bus + ed_offset(index); }
static uint32_t td_bus(const ohci *hc, uint32_t slot) { return hc->dma_bus + td_offset(slot); }

/* ED words: +0 control, +4 TailP, +8 HeadP, +12 NextED (OHCI 4.2.1) */
#define ED_CONTROL 0u
#define ED_TAILP   4u
#define ED_HEADP   8u
#define ED_NEXT    12u
/* TD words: +0 control, +4 CBP, +8 NextTD, +12 BE (OHCI 4.3.1.1) */
#define TD_CONTROL 0u
#define TD_CBP     4u
#define TD_NEXT    8u
#define TD_BE      12u

static uint32_t slot_of(const ohci *hc, uint32_t address)
{
    uint32_t offset = address - (hc->dma_bus + DMA_TD);
    if ((offset & 15u) != 0u || offset / 16u >= OHCI_MAX_TDS)
        return SLOT_NONE;
    return offset / 16u;
}

/* ---- transfer descriptor slots -------------------------------------------------------------------- */
static uint32_t td_take(ohci *hc)
{
    uint32_t i;
    for (i = 0u; i < OHCI_MAX_TDS; i++) {
        if (hc->tds[i].state == TD_FREE) {
            hc->tds[i].state = TD_TAIL;
            hc->tds[i].request = NULL;
            hc->tds[i].flags = 0u;
            hc->free_tds--;
            dma_set(hc, td_offset(i) + TD_CONTROL, TD_CC_UNUSED);
            dma_set(hc, td_offset(i) + TD_CBP, 0u);
            dma_set(hc, td_offset(i) + TD_NEXT, 0u);
            dma_set(hc, td_offset(i) + TD_BE, 0u);
            return i;
        }
    }
    return SLOT_NONE;
}

static void td_release(ohci *hc, uint32_t slot)
{
    hc->tds[slot].state = TD_FREE;
    hc->tds[slot].request = NULL;
    hc->free_tds++;
}

/* Bytes not yet transferred, from CurrentBufferPointer and BufferEnd (OHCI 4.3.1.3.1, 6.4.4.2). */
static uint32_t td_remaining(uint32_t cbp, uint32_t be)
{
    if (cbp == 0u)
        return 0u;
    if (((cbp ^ be) & ~(USB_PAGE_SIZE - 1u)) == 0u)
        return be - cbp + 1u;
    return (USB_PAGE_SIZE - (cbp & (USB_PAGE_SIZE - 1u))) + (be & (USB_PAGE_SIZE - 1u)) + 1u;
}

static uint32_t td_moved(const ohci *hc, uint32_t slot)
{
    uint32_t length = hc->tds[slot].length;
    uint32_t left = td_remaining(dma_get(hc, td_offset(slot) + TD_CBP), dma_get(hc, td_offset(slot) + TD_BE));
    return left > length ? 0u : length - left;
}

/* ---- completion queue ----------------------------------------------------------------------------- */
static void finish(ohci *hc, ohci_endpoint *ep, usb_request *request, usb_result result)
{
    usb_request *previous = NULL, *r = ep->first;
    while (r != NULL && r != request) {
        previous = r;
        r = r->next;
    }
    if (r == NULL)
        return;
    if (previous == NULL)
        ep->first = r->next;
    else
        previous->next = r->next;
    if (ep->last == r)
        ep->last = previous;
    r->result = result;
    r->state = REQ_COMPLETING;
    r->next = NULL;
    if (hc->complete_last == NULL)
        hc->complete_first = r;
    else
        hc->complete_last->next = r;
    hc->complete_last = r;
}

/* Callbacks run here only, oldest first. A callback may submit, abort or process again. */
static void deliver(ohci *hc)
{
    while (hc->complete_first != NULL) {
        usb_request *r = hc->complete_first;
        hc->complete_first = r->next;
        if (hc->complete_first == NULL)
            hc->complete_last = NULL;
        r->next = NULL;
        r->state = REQ_IDLE;
        if (r->done != NULL)
            r->done(r);
    }
}

/*
 * Remove TDs of an endpoint that is halted or skipped: those of one request (the oldest), or all
 * (only == NULL). TDs the card has already retired stay reserved until they come through the done queue.
 */
static void discard(ohci *hc, uint32_t index, const usb_request *only)
{
    ohci_endpoint *ep = &hc->endpoints[index];
    uint32_t headp, card_slot, slot, carry, retired = 1u, touched = 0u;

    sync_cpu(hc, ed_offset(index), 16u);
    headp = dma_get(hc, ed_offset(index) + ED_HEADP);
    card_slot = slot_of(hc, headp & PTR_MASK);
    carry = headp & ED_HEAD_C;

    for (slot = ep->head; slot != ep->tail; ) {
        ohci_td_shadow *td = &hc->tds[slot];
        uint32_t next = td->next;
        if (slot == card_slot) {
            uint32_t control;
            retired = 0u;
            touched = 1u;
            /* a TD partly transferred holds the next toggle itself (OHCI 4.3.1.3.4, 6.4.4.5.1) */
            sync_cpu(hc, td_offset(slot), 16u);
            control = dma_get(hc, td_offset(slot) + TD_CONTROL);
            if ((td->flags & TDF_CARRY) != 0u && (control & (2u << 24)) != 0u)
                carry = (control & (1u << 24)) != 0u ? ED_HEAD_C : 0u;
        }
        if (only != NULL && td->request != only)
            break;
        sync_cpu(hc, td_offset(slot), 16u);
        if (td->request != NULL && (td->flags & TDF_DATA) != 0u)
            td->request->actual += td_moved(hc, slot);
        if (retired != 0u) {
            td->state = TD_ORPHAN;
            td->request = NULL;
        } else {
            td_release(hc, slot);
        }
        slot = next;
    }
    ep->head = (uint8_t)slot;
    if (touched != 0u || card_slot == slot) {
        dma_set(hc, ed_offset(index) + ED_HEADP, td_bus(hc, slot) | carry | (headp & ED_HEAD_H));
        sync_card(hc, ed_offset(index), 16u);
    }
}

static void unhalt(ohci *hc, uint32_t index)
{
    uint32_t headp;
    sync_cpu(hc, ed_offset(index), 16u);
    headp = dma_get(hc, ed_offset(index) + ED_HEADP);
    dma_set(hc, ed_offset(index) + ED_HEADP, headp & ~(uint32_t)ED_HEAD_H);
    sync_card(hc, ed_offset(index), 16u);
}

static void fill_list(ohci *hc, uint32_t type)
{
    if (type == USB_TYPE_CONTROL)
        reg_write(hc, OHCI_COMMAND_STATUS, CMD_CLF);
    else if (type == USB_TYPE_BULK)
        reg_write(hc, OHCI_COMMAND_STATUS, CMD_BLF);
}

/* End every pending request of an endpoint without touching the card (it is gone or stopped). */
static void fail_endpoint(ohci *hc, uint32_t index, usb_result why)
{
    ohci_endpoint *ep = &hc->endpoints[index];
    uint32_t slot;
    for (slot = ep->head; slot != ep->tail; ) {
        uint32_t next = hc->tds[slot].next;
        td_release(hc, slot);
        slot = next;
    }
    ep->head = ep->tail;
    while (ep->first != NULL)
        finish(hc, ep, ep->first, why);
}

static void stop_all(ohci *hc, usb_result why)
{
    uint32_t i;
    hc->dead = 1u;
    hc->operational = 0u;
    for (i = 0u; i < OHCI_MAX_ENDPOINTS; i++)
        if (hc->endpoints[i].used != 0u)
            fail_endpoint(hc, i, why);
    /* the card no longer owns anything: take back the cancelled TDs */
    for (i = 0u; i < OHCI_MAX_TDS; i++)
        if (hc->tds[i].state == TD_ORPHAN)
            td_release(hc, i);
    hc->port_change = 1u;
}

void ohci_card_removed(ohci *hc)
{
    if (hc->dead == 0u)
        stop_all(hc, USB_ERR_GONE);
    deliver(hc);
}

static uint32_t card_present(ohci *hc)
{
    if (hc->dead != 0u)
        return 0u;
    if (reg_read(hc, OHCI_REVISION) == 0xFFFFFFFFu) {
        stop_all(hc, USB_ERR_GONE);
        return 0u;
    }
    return 1u;
}

/* ---- done queue ----------------------------------------------------------------------------------- */
static usb_result result_of(uint32_t cc)
{
    if (cc == CC_STALL)
        return USB_ERR_STALL;
    if (cc == CC_NOT_RESPONDING)
        return USB_ERR_NO_RESPONSE;
    if (cc == CC_UNDERRUN)
        return USB_ERR_SHORT;
    if (cc == CC_OVERRUN || cc == 12u || cc == 13u)     /* data, buffer overrun, buffer underrun */
        return USB_ERR_OVERRUN;
    return USB_ERR_TRANSMISSION;
}

static void retire(ohci *hc, uint32_t slot)
{
    ohci_td_shadow *td = &hc->tds[slot];
    ohci_endpoint *ep;
    usb_request *request;
    uint32_t index, flags, cc, moved;

    if (td->state == TD_ORPHAN) {
        td_release(hc, slot);
        return;
    }
    if (td->state != TD_USED) {
        hc->bad_done_entries++;
        return;
    }
    index = td->endpoint;
    ep = &hc->endpoints[index];
    request = td->request;
    flags = td->flags;
    if (ep->head != slot) {                 /* the card retires an endpoint's TDs in order */
        hc->bad_done_entries++;
        return;
    }
    sync_cpu(hc, td_offset(slot), 16u);
    cc = dma_get(hc, td_offset(slot) + TD_CONTROL) >> 28;
    moved = td_moved(hc, slot);
    ep->head = td->next;
    td_release(hc, slot);
    if ((flags & TDF_DATA) != 0u)
        request->actual += moved;

    if (cc == CC_NONE) {
        if ((flags & TDF_LAST) != 0u) {
            usb_result result = USB_OK;
            if ((request->flags & USB_XFER_SHORT_OK) == 0u && request->actual < request->length)
                result = USB_ERR_SHORT;     /* control: the data stage ended early */
            finish(hc, ep, request, result);
        }
        return;
    }
    if (cc == CC_UNDERRUN && ep->type != USB_TYPE_CONTROL && ep->direction_in != 0u
        && (flags & TDF_DATA) != 0u) {
        /* a short packet ends the transfer: drop the rest and let the endpoint run (OHCI 4.3.1.3.5, 5.2.9) */
        discard(hc, index, request);
        unhalt(hc, index);
        finish(hc, ep, request, (request->flags & USB_XFER_SHORT_OK) != 0u ? USB_OK : USB_ERR_SHORT);
        fill_list(hc, ep->type);
        return;
    }
    /* any other condition code: the card has halted the endpoint (OHCI 4.3.3.1) */
    discard(hc, index, request);
    finish(hc, ep, request, result_of(cc));
    if (ep->type == USB_TYPE_CONTROL) {
        unhalt(hc, index);                  /* the next SETUP ends a protocol stall (USB 2.0 8.5.3.4) */
        fill_list(hc, ep->type);
    } else {
        ep->halted = 1u;
        discard(hc, index, NULL);
        while (ep->first != NULL)
            finish(hc, ep, ep->first, USB_ERR_HALTED);
    }
}

static void harvest(ohci *hc)
{
    uint8_t order[OHCI_MAX_TDS];
    uint32_t head, count = 0u;

    sync_cpu(hc, DMA_HCCA + HCCA_DONE_HEAD, 4u);
    head = dma_get(hc, DMA_HCCA + HCCA_DONE_HEAD) & PTR_MASK;
    /* WritebackDoneHead may be cleared once the head is saved: the card then may write the next one
     * (OHCI 7.1.4) */
    reg_write(hc, OHCI_INTERRUPT_STATUS, INT_WDH);
    while (head != 0u && count < OHCI_MAX_TDS) {
        uint32_t slot = slot_of(hc, head);
        if (slot == SLOT_NONE) {
            hc->bad_done_entries++;
            break;
        }
        order[count++] = (uint8_t)slot;
        sync_cpu(hc, td_offset(slot), 16u);
        head = dma_get(hc, td_offset(slot) + TD_NEXT) & PTR_MASK;
    }
    while (count > 0u)
        retire(hc, order[--count]);
}

/* Wait until the card starts another frame: after that it has let go of anything skipped or unlinked
 * (OHCI 5.2.8.4 for sKip; 5.2.7.1.2 for a list that was switched off or an unlinked ED). */
static void wait_frame(ohci *hc)
{
    uint32_t start, i;
    if (hc->operational == 0u || card_present(hc) == 0u)
        return;
    start = reg_read(hc, OHCI_FM_NUMBER) & 0xFFFFu;
    for (i = 0u; i < 200u; i++) {
        hc->platform.delay_us(hc->platform.context, 100u);
        if ((reg_read(hc, OHCI_FM_NUMBER) & 0xFFFFu) != start)
            break;
    }
}

static void set_skip(ohci *hc, uint32_t index, uint32_t skip)
{
    uint32_t control = dma_get(hc, ed_offset(index) + ED_CONTROL);
    control = skip != 0u ? (control | ED_K) : (control & ~(uint32_t)ED_K);
    dma_set(hc, ed_offset(index) + ED_CONTROL, control);
    sync_card(hc, ed_offset(index), 16u);
}

static void cancel(ohci *hc, uint32_t index, usb_result why)
{
    ohci_endpoint *ep = &hc->endpoints[index];
    usb_request *r;
    uint32_t status;

    if (card_present(hc) == 0u)
        return;                             /* stop_all() has ended everything */
    set_skip(hc, index, 1u);
    wait_frame(hc);
    status = reg_read(hc, OHCI_INTERRUPT_STATUS);
    if (hc->dead != 0u || status == 0xFFFFFFFFu) {
        (void)card_present(hc);
        return;
    }
    if ((status & INT_WDH) != 0u)
        harvest(hc);                        /* transfers that did finish report success */
    discard(hc, index, NULL);
    for (r = ep->first; r != NULL; r = ep->first)
        finish(hc, ep, r, why);
    sync_cpu(hc, ed_offset(index), 16u);
    if ((dma_get(hc, ed_offset(index) + ED_HEADP) & ED_HEAD_H) != 0u) {
        /* halted by an error whose TD we have just cancelled */
        if (ep->type == USB_TYPE_CONTROL)
            unhalt(hc, index);
        else
            ep->halted = 1u;
    }
    set_skip(hc, index, 0u);
    fill_list(hc, ep->type);
}

/* ---- endpoints ------------------------------------------------------------------------------------ */
/*
 * The interrupt table: 32 lists, one per frame number modulo 32, sharing their tails, longest period
 * first (OHCI 5.2.7.2). Every NextED is set before something points to that ED.
 */
static void rebuild_periodic(ohci *hc)
{
    uint32_t head[6][32];
    uint32_t level, phase, i;

    for (level = 0u; level < 6u; level++) {
        uint32_t period = 1u << level;
        for (phase = 0u; phase < period; phase++) {
            uint32_t next = level == 0u ? 0u : head[level - 1u][phase % (period / 2u)];
            for (i = OHCI_MAX_ENDPOINTS; i > 0u; i--) {
                const ohci_endpoint *ep = &hc->endpoints[i - 1u];
                if (ep->used == EP_OPEN && ep->type == USB_TYPE_INTERRUPT && ep->period == period
                    && ep->phase == phase) {
                    dma_set(hc, ed_offset(i - 1u) + ED_NEXT, next);
                    sync_card(hc, ed_offset(i - 1u), 16u);
                    next = ed_bus(hc, i - 1u);
                }
            }
            head[level][phase] = next;
        }
    }
    for (i = 0u; i < 32u; i++)
        dma_set(hc, DMA_HCCA + 4u * i, head[5][i]);
    sync_card(hc, DMA_HCCA, 128u);
}

static void choose_period(ohci *hc, ohci_endpoint *ep, uint32_t interval)
{
    uint32_t period = 32u, phase, i, best = 0u, best_load = 0xFFFFFFFFu;
    while (period > 1u && period > interval)
        period /= 2u;
    for (phase = 0u; phase < period; phase++) {
        uint32_t load = 0u;
        for (i = 0u; i < OHCI_MAX_ENDPOINTS; i++) {
            const ohci_endpoint *other = &hc->endpoints[i];
            if (other != ep && other->used == EP_OPEN && other->type == USB_TYPE_INTERRUPT) {
                uint32_t common = other->period < period ? other->period : period;
                if (other->phase % common == phase % common)
                    load += 32u / other->period;
            }
        }
        if (load < best_load) {
            best_load = load;
            best = phase;
        }
    }
    ep->period = (uint8_t)period;
    ep->phase = (uint8_t)best;
}

static usb_result check_params(const usb_endpoint_params *p)
{
    uint32_t limit = p->speed == USB_SPEED_LOW ? 8u : 64u;
    if (p->device > 127u || (p->address & 0x70u) != 0u)
        return USB_ERR_INVALID;
    if (p->type == USB_TYPE_ISOCHRONOUS || p->type > USB_TYPE_INTERRUPT)
        return USB_ERR_INVALID;
    if (p->type == USB_TYPE_BULK && p->speed == USB_SPEED_LOW)
        return USB_ERR_INVALID;             /* USB 2.0 5.8 */
    if (p->max_packet == 0u || p->max_packet > limit)
        return USB_ERR_INVALID;
    return USB_OK;
}

static usb_result endpoint_open(void *context, const usb_endpoint_params *p, uint32_t *endpoint)
{
    ohci *hc = (ohci *)context;
    ohci_endpoint *ep;
    uint32_t index, tail, control, direction = 0u;
    usb_result result = check_params(p);

    if (result != USB_OK)
        return result;
    if (card_present(hc) == 0u)
        return USB_ERR_GONE;
    for (index = 0u; index < OHCI_MAX_ENDPOINTS; index++)
        if (hc->endpoints[index].used == 0u)
            break;
    if (index == OHCI_MAX_ENDPOINTS)
        return USB_ERR_NO_MEMORY;
    tail = td_take(hc);
    if (tail == SLOT_NONE)
        return USB_ERR_NO_MEMORY;

    ep = &hc->endpoints[index];
    ep->first = NULL;
    ep->last = NULL;
    ep->type = p->type;
    ep->direction_in = (p->address & USB_DIR_IN) != 0u ? 1u : 0u;
    ep->max_packet = p->max_packet;
    ep->halted = 0u;
    ep->head = (uint8_t)tail;
    ep->tail = (uint8_t)tail;
    if (p->type != USB_TYPE_CONTROL)
        direction = ep->direction_in != 0u ? TD_DP_IN : TD_DP_OUT;
    control = p->device | ((p->address & 0x0Fu) << 7) | (direction << 11) | (p->max_packet << 16);
    if (p->speed == USB_SPEED_LOW)
        control |= ED_S;
    dma_set(hc, ed_offset(index) + ED_CONTROL, control);
    dma_set(hc, ed_offset(index) + ED_TAILP, td_bus(hc, tail));
    dma_set(hc, ed_offset(index) + ED_HEADP, td_bus(hc, tail));
    dma_set(hc, ed_offset(index) + ED_NEXT, 0u);
    ep->used = EP_OPEN;

    if (p->type == USB_TYPE_INTERRUPT) {
        choose_period(hc, ep, p->interval);
        sync_card(hc, td_offset(tail), 16u);
        rebuild_periodic(hc);
    } else {
        uint32_t reg = p->type == USB_TYPE_CONTROL ? OHCI_CONTROL_HEAD_ED : OHCI_BULK_HEAD_ED;
        dma_set(hc, ed_offset(index) + ED_NEXT, reg_read(hc, reg));
        sync_card(hc, ed_offset(index), 16u);
        sync_card(hc, td_offset(tail), 16u);
        reg_write(hc, reg, ed_bus(hc, index));
    }
    *endpoint = index + 1u;
    return USB_OK;
}

/* Take a control or bulk ED out of its list, with the list stopped (OHCI 5.2.7.1.2). */
static void unlink_listed(ohci *hc, uint32_t index)
{
    uint32_t control_list = hc->endpoints[index].type == USB_TYPE_CONTROL ? 1u : 0u;
    uint32_t enable = control_list != 0u ? CTL_CLE : CTL_BLE;
    uint32_t head_reg = control_list != 0u ? OHCI_CONTROL_HEAD_ED : OHCI_BULK_HEAD_ED;
    uint32_t current_reg = control_list != 0u ? OHCI_CONTROL_CURRENT_ED : OHCI_BULK_CURRENT_ED;
    uint32_t next, i, address = ed_bus(hc, index);

    hc->control_value &= ~enable;
    reg_write(hc, OHCI_CONTROL, hc->control_value);
    wait_frame(hc);
    if (hc->dead != 0u)
        return;
    sync_cpu(hc, ed_offset(index), 16u);
    next = dma_get(hc, ed_offset(index) + ED_NEXT);
    if (reg_read(hc, head_reg) == address) {
        reg_write(hc, head_reg, next);
    } else {
        for (i = 0u; i < OHCI_MAX_ENDPOINTS; i++) {
            if (i != index && hc->endpoints[i].used != 0u && hc->endpoints[i].type == hc->endpoints[index].type
                && dma_get(hc, ed_offset(i) + ED_NEXT) == address) {
                dma_set(hc, ed_offset(i) + ED_NEXT, next);
                sync_card(hc, ed_offset(i), 16u);
                break;
            }
        }
    }
    reg_write(hc, current_reg, 0u);
    hc->control_value |= enable;
    reg_write(hc, OHCI_CONTROL, hc->control_value);
    fill_list(hc, hc->endpoints[index].type);
}

static ohci_endpoint *endpoint_of(ohci *hc, uint32_t handle)
{
    if (handle == 0u || handle > OHCI_MAX_ENDPOINTS || hc->endpoints[handle - 1u].used == 0u)
        return NULL;
    return &hc->endpoints[handle - 1u];
}

static void endpoint_abort(void *context, uint32_t handle, usb_result why)
{
    ohci *hc = (ohci *)context;
    if (endpoint_of(hc, handle) != NULL)
        cancel(hc, handle - 1u, why);
    deliver(hc);
}

static void endpoint_close(void *context, uint32_t handle, usb_result why)
{
    ohci *hc = (ohci *)context;
    ohci_endpoint *ep = endpoint_of(hc, handle);
    uint32_t index;

    if (ep == NULL || ep->used != EP_OPEN)
        return;
    index = handle - 1u;
    ep->used = EP_CLOSING;                  /* a callback may not submit any more */
    cancel(hc, index, why);
    if (card_present(hc) != 0u) {
        set_skip(hc, index, 1u);
        if (ep->type == USB_TYPE_INTERRUPT) {
            rebuild_periodic(hc);
            wait_frame(hc);
        } else {
            unlink_listed(hc, index);
        }
    }
    td_release(hc, ep->tail);
    ep->used = 0u;
    deliver(hc);
}

static usb_result endpoint_reset_halt(void *context, uint32_t handle)
{
    ohci *hc = (ohci *)context;
    ohci_endpoint *ep = endpoint_of(hc, handle);
    uint32_t index, headp;

    if (ep == NULL || card_present(hc) == 0u)
        return USB_ERR_GONE;
    if (ep->first != NULL)
        return USB_ERR_INVALID;             /* abort first */
    index = handle - 1u;
    set_skip(hc, index, 1u);
    wait_frame(hc);
    if (hc->dead != 0u)
        return USB_ERR_GONE;
    sync_cpu(hc, ed_offset(index), 16u);
    headp = dma_get(hc, ed_offset(index) + ED_HEADP);
    dma_set(hc, ed_offset(index) + ED_HEADP, headp & PTR_MASK);     /* clears H and C: DATA0 */
    sync_card(hc, ed_offset(index), 16u);
    ep->halted = 0u;
    set_skip(hc, index, 0u);
    fill_list(hc, ep->type);
    return USB_OK;
}

/* ---- submitting ----------------------------------------------------------------------------------- */
static uint32_t buffer_address(const usb_request *r, uint32_t position)
{
    if (r->pages != NULL) {
        uint32_t at = r->bus + position;
        return r->pages[at / USB_PAGE_SIZE] + (at % USB_PAGE_SIZE);
    }
    return r->bus + position;
}

/*
 * Bytes of the TD that starts at `position`: a TD reaches over at most two pages (OHCI 4.3.1.3.1), and
 * every TD but the last must end on a packet boundary or the transfer would end there.
 */
static uint32_t piece_length(const usb_request *r, uint32_t position, uint32_t max_packet)
{
    uint32_t room = 2u * USB_PAGE_SIZE - (buffer_address(r, position) % USB_PAGE_SIZE);
    uint32_t left = r->length - position;
    return left <= room ? left : room - (room % max_packet);
}

/* Fill the endpoint's tail TD and give it a new empty tail. The caller has checked free_tds. */
static void append(ohci *hc, uint32_t index, usb_request *r, uint32_t control, uint32_t first_byte,
                   uint32_t last_byte, uint32_t length, uint32_t flags)
{
    ohci_endpoint *ep = &hc->endpoints[index];
    uint32_t slot = ep->tail;
    uint32_t tail = td_take(hc);
    ohci_td_shadow *td = &hc->tds[slot];

    td->state = TD_USED;
    td->request = r;
    td->endpoint = (uint8_t)index;
    td->flags = (uint8_t)flags;
    td->length = length;
    td->next = (uint8_t)tail;
    dma_set(hc, td_offset(slot) + TD_CONTROL, control | TD_CC_UNUSED);
    dma_set(hc, td_offset(slot) + TD_CBP, first_byte);
    dma_set(hc, td_offset(slot) + TD_NEXT, td_bus(hc, tail));
    dma_set(hc, td_offset(slot) + TD_BE, last_byte);
    sync_card(hc, td_offset(slot), 16u);
    sync_card(hc, td_offset(tail), 16u);
    ep->tail = (uint8_t)tail;
}

static uint32_t td_word(uint32_t pid, uint32_t toggle, uint32_t delay, uint32_t rounding)
{
    return (pid << 19) | (delay << 21) | (toggle << 24) | (rounding != 0u ? TD_R : 0u);
}

#define DELAY_NOW   0u      /* done queue at the end of this frame */
#define DELAY_LATER 6u      /* intermediate TDs: at most six frames later (never "no interrupt") */

static void queue_control(ohci *hc, uint32_t index, usb_request *r)
{
    uint32_t slot = hc->endpoints[index].tail;
    uint32_t setup = DMA_SETUP + 8u * slot;
    uint32_t in = (r->setup[0] & USB_DIR_IN) != 0u && r->length != 0u ? 1u : 0u;
    uint32_t i;

    for (i = 0u; i < 8u; i++)
        hc->dma[setup + i] = r->setup[i];
    sync_card(hc, setup, 8u);
    append(hc, index, r, td_word(TD_DP_SETUP, TD_T_DATA0, DELAY_LATER, 0u),
           hc->dma_bus + setup, hc->dma_bus + setup + 7u, 8u, 0u);
    if (r->length != 0u)
        append(hc, index, r, td_word(in != 0u ? TD_DP_IN : TD_DP_OUT, TD_T_DATA1, DELAY_LATER, in),
               buffer_address(r, 0u), buffer_address(r, r->length - 1u), r->length, TDF_DATA);
    /* status stage: the other direction, always DATA1 (USB 2.0 8.5.3) */
    append(hc, index, r, td_word(in != 0u ? TD_DP_OUT : TD_DP_IN, TD_T_DATA1, DELAY_NOW, 0u),
           0u, 0u, 0u, TDF_LAST);
}

static void queue_data(ohci *hc, uint32_t index, usb_request *r, uint32_t zero_packet)
{
    const ohci_endpoint *ep = &hc->endpoints[index];
    uint32_t pid = ep->direction_in != 0u ? TD_DP_IN : TD_DP_OUT;
    uint32_t short_ok = ep->direction_in != 0u && (r->flags & USB_XFER_SHORT_OK) != 0u ? 1u : 0u;
    uint32_t position = 0u;

    while (position < r->length) {
        uint32_t length = piece_length(r, position, ep->max_packet);
        uint32_t last = position + length == r->length && zero_packet == 0u ? 1u : 0u;
        append(hc, index, r,
               td_word(pid, TD_T_CARRY, last != 0u ? DELAY_NOW : DELAY_LATER, last != 0u ? short_ok : 0u),
               buffer_address(r, position), buffer_address(r, position + length - 1u), length,
               TDF_DATA | TDF_CARRY | (last != 0u ? TDF_LAST : 0u));
        position += length;
    }
    if (r->length == 0u || zero_packet != 0u)
        append(hc, index, r, td_word(pid, TD_T_CARRY, DELAY_NOW, short_ok), 0u, 0u, 0u,
               TDF_DATA | TDF_CARRY | TDF_LAST);
}

static usb_result submit(void *context, uint32_t handle, usb_request *r)
{
    ohci *hc = (ohci *)context;
    ohci_endpoint *ep = endpoint_of(hc, handle);
    uint32_t index, needed = 0u, position = 0u, zero_packet = 0u;

    if (card_present(hc) == 0u || ep == NULL || ep->used != EP_OPEN)
        return USB_ERR_GONE;
    if (r->state != REQ_IDLE || (r->length != 0u && r->pages == NULL && r->bus == 0u)
        || (r->pages != NULL && r->bus >= USB_PAGE_SIZE))
        return USB_ERR_INVALID;
    if (ep->halted != 0u)
        return USB_ERR_HALTED;
    index = handle - 1u;
    if (ep->type == USB_TYPE_CONTROL) {
        if (r->length > CONTROL_DATA_MAX || usb_le16(r->setup + 6) != r->length)
            return USB_ERR_INVALID;
        needed = r->length != 0u ? 3u : 2u;
    } else {
        zero_packet = (r->flags & USB_XFER_ZERO_PACKET) != 0u && ep->direction_in == 0u && r->length != 0u
                      && r->length % ep->max_packet == 0u ? 1u : 0u;
        while (position < r->length && needed <= OHCI_MAX_TDS) {
            position += piece_length(r, position, ep->max_packet);
            needed++;
        }
        if (r->length == 0u || zero_packet != 0u)
            needed++;
    }
    if (needed > hc->free_tds)
        return USB_ERR_NO_MEMORY;

    r->result = USB_PENDING;
    r->actual = 0u;
    r->state = REQ_PENDING;
    r->next = NULL;
    if (ep->last == NULL)
        ep->first = r;
    else
        ep->last->next = r;
    ep->last = r;

    if (ep->type == USB_TYPE_CONTROL)
        queue_control(hc, index, r);
    else
        queue_data(hc, index, r, zero_packet);
    /* everything is in memory: now let the card see it */
    dma_set(hc, ed_offset(index) + ED_TAILP, td_bus(hc, ep->tail));
    sync_card(hc, ed_offset(index), 16u);
    fill_list(hc, ep->type);
    return USB_OK;
}

/* ---- root hub ------------------------------------------------------------------------------------- */
static uint32_t port_count(void *context)
{
    return ((const ohci *)context)->port_count;
}

static uint32_t port_status(void *context, uint32_t port)
{
    ohci *hc = (ohci *)context;
    uint32_t value;
    if (hc->dead != 0u || port > hc->port_count)
        return 0u;
    value = reg_read(hc, port == 0u ? OHCI_RH_STATUS : OHCI_RH_PORT_STATUS + 4u * (port - 1u));
    if (value == 0xFFFFFFFFu) {
        (void)card_present(hc);
        return 0u;
    }
    /* the register's low and change bits are those of wPortStatus/wPortChange (OHCI 7.4.4) */
    return value & (port == 0u ? 0x00020002u : 0x001F031Fu);
}

static void port_feature(void *context, uint32_t port, uint32_t feature, int set)
{
    ohci *hc = (ohci *)context;
    uint32_t reg, bit = 0u;

    if (hc->dead != 0u || port > hc->port_count)
        return;
    if (port == 0u) {
        if (set == 0 && feature == USB_C_HUB_OVER_CURRENT)
            reg_write(hc, OHCI_RH_STATUS, 0x00020000u);         /* OCIC */
        return;
    }
    reg = OHCI_RH_PORT_STATUS + 4u * (port - 1u);
    if (set != 0) {
        if (feature == USB_PORT_POWER && (hc->global_power_ports & USB_PORT_BIT(port)) != 0u)
            reg_write(hc, OHCI_RH_STATUS, 0x00010000u);         /* SetGlobalPower */
        if (feature == USB_PORT_ENABLE || feature == USB_PORT_SUSPEND || feature == USB_PORT_RESET
            || feature == USB_PORT_POWER)
            bit = USB_PORT_BIT(feature);
    } else {
        if (feature == USB_PORT_ENABLE)
            bit = 0x001u;                                       /* ClearPortEnable */
        else if (feature == USB_PORT_SUSPEND)
            bit = 0x008u;                                       /* ClearSuspendStatus */
        else if (feature == USB_PORT_POWER)
            bit = 0x200u;                                       /* ClearPortPower */
        else if (feature >= USB_C_PORT_CONNECTION && feature <= USB_C_PORT_RESET)
            bit = USB_PORT_BIT(feature);
    }
    if (bit != 0u)
        reg_write(hc, reg, bit);
}

static uint32_t take_port_change(void *context)
{
    ohci *hc = (ohci *)context;
    uint32_t changed = hc->port_change;
    hc->port_change = 0u;
    return changed;
}

static uint32_t alive(void *context)
{
    ohci *hc = (ohci *)context;
    uint32_t present = card_present(hc);
    deliver(hc);
    return present;
}

static void process(void *context)
{
    ohci_process((ohci *)context);
}

/* ---- interrupt and task level --------------------------------------------------------------------- */
uint32_t ohci_interrupt(ohci *hc)
{
    uint32_t status, enabled, work = 0u;

    if (hc->dead != 0u)
        return 0u;
    status = reg_read(hc, OHCI_INTERRUPT_STATUS);
    if (status == 0xFFFFFFFFu)
        return OHCI_IRQ_ERROR;
    enabled = reg_read(hc, OHCI_INTERRUPT_ENABLE);
    if ((enabled & INT_MIE) == 0u)
        return 0u;
    status &= enabled & ~(uint32_t)INT_MIE;
    if (status == 0u)
        return 0u;
    reg_write(hc, OHCI_INTERRUPT_DISABLE, INT_MIE);
    if ((status & INT_WDH) != 0u)
        work |= OHCI_IRQ_DONE;
    if ((status & INT_RHSC) != 0u)
        work |= OHCI_IRQ_PORT;
    if ((status & (INT_UE | INT_SO)) != 0u)
        work |= OHCI_IRQ_ERROR;
    return work != 0u ? work : OHCI_IRQ_OTHER;
}

void ohci_process(ohci *hc)
{
    uint32_t status;

    if (hc->dead == 0u) {
        status = reg_read(hc, OHCI_INTERRUPT_STATUS);
        if (status == 0xFFFFFFFFu) {
            stop_all(hc, USB_ERR_GONE);
        } else if ((status & INT_UE) != 0u) {
            reg_write(hc, OHCI_INTERRUPT_DISABLE, INT_MIE);
            reg_write(hc, OHCI_CONTROL, hc->control_value & CTL_KEEP);
            stop_all(hc, USB_ERR_HOST);
        } else {
            if ((status & INT_WDH) != 0u)
                harvest(hc);
            if ((status & INT_RHSC) != 0u)
                hc->port_change = 1u;
            if ((status & INT_SO) != 0u)
                hc->scheduling_overruns++;
            status &= INT_SO | INT_SF | INT_RD | INT_FNO | INT_RHSC;
            if (status != 0u)
                reg_write(hc, OHCI_INTERRUPT_STATUS, status);
            if (hc->dead == 0u)
                reg_write(hc, OHCI_INTERRUPT_ENABLE, INT_MIE);
        }
    }
    deliver(hc);
}

void ohci_shutdown(ohci *hc)
{
    if (hc->dead == 0u) {
        reg_write(hc, OHCI_INTERRUPT_DISABLE, INT_MIE);
        reg_write(hc, OHCI_CONTROL, hc->control_value & CTL_KEEP);    /* HCFS 00: USBRESET */
        stop_all(hc, USB_ERR_ABORTED);
    }
    deliver(hc);
}

usb_result ohci_init(ohci *hc, const ohci_platform *platform, void *dma, uint32_t dma_bus, uint32_t dma_size)
{
    uint8_t *bytes = (uint8_t *)hc;
    uint32_t i, value, interval, largest, descriptor;

    for (i = 0u; i < (uint32_t)sizeof *hc; i++)
        bytes[i] = 0u;
    hc->dead = 1u;                          /* until the card runs */
    if (dma == NULL || dma_size < OHCI_DMA_SIZE || (dma_bus & 0xFFu) != 0u || dma_bus == 0u)
        return USB_ERR_INVALID;
    hc->platform.context = platform->context;
    hc->platform.read32 = platform->read32;
    hc->platform.write32 = platform->write32;
    hc->platform.sync = platform->sync;
    hc->platform.delay_us = platform->delay_us;
    hc->dma = (uint8_t *)dma;
    hc->dma_bus = dma_bus;
    hc->free_tds = OHCI_MAX_TDS;
    for (i = 0u; i < OHCI_DMA_SIZE; i++)
        hc->dma[i] = 0u;
    sync_card(hc, 0u, OHCI_DMA_SIZE);

    hc->ops.port_count = port_count;
    hc->ops.port_status = port_status;
    hc->ops.port_feature = port_feature;
    hc->ops.endpoint_open = endpoint_open;
    hc->ops.endpoint_close = endpoint_close;
    hc->ops.submit = submit;
    hc->ops.abort = endpoint_abort;
    hc->ops.reset_halt = endpoint_reset_halt;
    hc->ops.process = process;
    hc->ops.take_port_change = take_port_change;
    hc->ops.alive = alive;

    value = reg_read(hc, OHCI_REVISION);
    if (value == 0xFFFFFFFFu || (value & 0xFFu) != 0x10u)
        return USB_ERR_HOST;

    /* take over (OHCI 5.1.1.3); the ownership change needs the firmware's interrupts still enabled */
    value = reg_read(hc, OHCI_CONTROL);
    if ((value & CTL_IR) != 0u) {
        reg_write(hc, OHCI_COMMAND_STATUS, CMD_OCR);
        for (i = 0u; i < 1000u && (reg_read(hc, OHCI_CONTROL) & CTL_IR) != 0u; i++)
            delay_ms(hc, 1u);
        if ((reg_read(hc, OHCI_CONTROL) & CTL_IR) != 0u)
            return USB_ERR_HOST;
    } else if ((value & CTL_HCFS) != CTL_RESET && (value & CTL_HCFS) != CTL_OPERATIONAL) {
        reg_write(hc, OHCI_CONTROL, (value & ~(uint32_t)CTL_HCFS) | CTL_RESUME);
        delay_ms(hc, 20u);
    }
    reg_write(hc, OHCI_INTERRUPT_DISABLE, INT_MIE | INT_DEFINED);
    hc->control_value = reg_read(hc, OHCI_CONTROL) & CTL_KEEP;
    interval = reg_read(hc, OHCI_FM_INTERVAL) & 0x3FFFu;
    reg_write(hc, OHCI_CONTROL, hc->control_value); /* USBRESET: reset signalling on the bus: all devices forget */
    delay_ms(hc, 50u);
    reg_write(hc, OHCI_COMMAND_STATUS, CMD_HCR);
    for (i = 0u; i < 100u && (reg_read(hc, OHCI_COMMAND_STATUS) & CMD_HCR) != 0u; i++)
        hc->platform.delay_us(hc->platform.context, 1u);
    if ((reg_read(hc, OHCI_COMMAND_STATUS) & CMD_HCR) != 0u)
        return USB_ERR_HOST;

    /* now suspended: no delays until operational, which must follow within 2 ms (OHCI 5.1.1.4) */
    if (interval < 11000u || interval > 13000u)
        interval = 0x2EDFu;                         /* 11999: 1 ms of 12 MHz bit times */
    largest = ((interval - 210u) * 6u) / 7u;        /* FSLargestDataPacket (OHCI 5.4) */
    /* FrameIntervalToggle: the inverse of FrameRemainingToggle (OHCI 5.4) */
    value = (reg_read(hc, OHCI_FM_REMAINING) & FM_FIT) ^ FM_FIT;
    value |= reg_read(hc, OHCI_FM_INTERVAL) & FM_RESERVED;
    reg_write(hc, OHCI_FM_INTERVAL, value | (largest << 16) | interval);
    reg_write(hc, OHCI_HCCA, dma_bus + DMA_HCCA);
    reg_write(hc, OHCI_CONTROL_HEAD_ED, 0u);
    reg_write(hc, OHCI_BULK_HEAD_ED, 0u);
    reg_write(hc, OHCI_PERIODIC_START, (interval * 9u) / 10u);
    /* HcLSThreshold is left alone: the driver may not change it (OHCI 7.3.5) */
    reg_write(hc, OHCI_INTERRUPT_STATUS, INT_DEFINED);
    reg_write(hc, OHCI_INTERRUPT_ENABLE, INT_MIE | INT_SO | INT_WDH | INT_UE | INT_RHSC);
    hc->control_value |= CTL_CBSR_4_1 | CTL_PLE | CTL_CLE | CTL_BLE | CTL_OPERATIONAL;
    reg_write(hc, OHCI_CONTROL, hc->control_value);
    hc->dead = 0u;
    hc->operational = 1u;

    /* root hub power (OHCI 7.4.1 to 7.4.4) */
    descriptor = reg_read(hc, OHCI_RH_DESCRIPTOR_A);
    hc->port_count = descriptor & 0xFFu;
    if (hc->port_count > OHCI_MAX_PORTS)
        hc->port_count = OHCI_MAX_PORTS;
    /* every port, unless ports are switched one by one (PowerSwitchingMode and PortPowerControlMask) */
    value = (descriptor & 0x100u) != 0u ? reg_read(hc, OHCI_RH_DESCRIPTOR_B) >> 16 : 0u;
    hc->global_power_ports = ~value & 0xFFFEu;
    if ((descriptor & 0x200u) == 0u) {                  /* not "no power switching" */
        for (i = 1u; i <= hc->port_count; i++)
            port_feature(hc, i, USB_PORT_POWER, 1);
        delay_ms(hc, 2u * (descriptor >> 24));          /* PowerOnToPowerGoodTime */
    }
    hc->port_change = 1u;
    return USB_OK;
}
