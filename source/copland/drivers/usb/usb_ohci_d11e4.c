/*
 * usb_ohci_d11e4.c: USBOHCIPlugIn (Mac OS Folder:Hardware Support), the D11E4 side of usb_ohci_table.c:
 * the PCI card, its registers, its interrupt and memory it can reach.
 *
 * DriverFamilyMatching compares a node's "name" and "compatible" with the two names of
 * TheDriverDescription (it does not look at the class code), so the plug-in checks the class code itself.
 * A card under another name and without "compatible" is not found.
 *
 * Coherence: D11E4's own PCI bus master drivers never invalidate the cache; its mesh plug-in writes its
 * DMA command blocks out with dcbst. What the card is about to read is written out the same way; what
 * the card wrote needs no cache call.
 */
#include "usb_d11e4.h"
#include "usb_ohci_glue.h"
#include "usb_mailbox.h"

extern OSStatus GetInterruptFunctions(uint32_t set, uint32_t member, void **refCon, const void **handler,
                                      const void **enabler, const void **disabler);
extern OSStatus InstallInterruptFunctions(uint32_t set, uint32_t member, void *refCon, const void *handler,
                                          const void *enabler, const void *disabler);
/* PCILib: OSErr results, a 16-bit value in the machine's order */
extern int16_t ExpMgrConfigReadWord(const RegRef *node, const void *offset, uint16_t *value);
extern int16_t ExpMgrConfigWriteWord(const RegRef *node, const void *offset, uint16_t value);

#define PCI_CLASS_OHCI      0x000C0310u
#define PCI_COMMAND         ((const void *)4)
#define PCI_COMMAND_MEMORY  0x0002u
#define PCI_COMMAND_MASTER  0x0004u
#define PCI_BAR0            0x10u
#define ADDRESSES_MAX       8u
#define PAGE                4096u
#define BLOCK_PAGES_MAX     8u
#define BLOCKS_MAX          (USB_OHCI_CARDS * 20u)  /* per card: two bus blocks and 16 transfer buffers */

typedef struct IOPreparation {          /* IOPreparationTable */
    uint32_t options, state, preparationID, addressSpace, granularity, firstPrepared, lengthPrepared,
             mappingEntryCount, logicalMapping, physicalMapping, rangeBase, rangeLength;
} IOPreparation;

typedef struct ohci_machine {
    volatile uint32_t *registers;
    RegRef             entry;
    uint32_t           command;             /* as we found it */
    uint32_t           has_interrupt, set, member;
    void              *old_refcon;
    const void        *old_handler, *enabler, *disabler;
} ohci_machine;

typedef struct ohci_memory { uint32_t area, preparation; } ohci_memory;

static ohci_machine machines[USB_OHCI_CARDS];
static ohci_memory  memory[BLOCKS_MAX];

/* ---- registers ------------------------------------------------------------------------------------ */
static uint32_t register_read(void *context, uint32_t offset)
{
    ohci_machine *m = (ohci_machine *)context;
    uint32_t value;
    __asm__ volatile("lwbrx %0,0,%1\n\teieio" : "=r"(value) : "r"(m->registers + offset / 4u) : "memory");
    return value;
}

static void register_write(void *context, uint32_t offset, uint32_t value)
{
    ohci_machine *m = (ohci_machine *)context;
    __asm__ volatile("stwbrx %0,0,%1\n\teieio" : : "r"(value), "r"(m->registers + offset / 4u) : "memory");
}

static void memory_sync(void *context, const volatile void *address, uint32_t length, uint32_t direction)
{
    (void)context;
    if (direction == OHCI_SYNC_FOR_CARD) {
        uintptr_t line = (uintptr_t)address & ~(uintptr_t)31u, end = (uintptr_t)address + length;
        for (; line < end; line += 32u)
            __asm__ volatile("dcbst 0,%0" : : "r"(line) : "memory");
    }
    __asm__ volatile("sync" : : : "memory");
}

static void delay_us(void *context, uint32_t microseconds)
{
    (void)context;
    (void)DelayFor(-(int32_t)microseconds);
}

/* ---- the card -------------------------------------------------------------------------------------- */
static int property(const RegRef *entry, const char *name, void *value, uint32_t room, uint32_t *size)
{
    *size = room;
    return RegGetProperty(0u, entry, name, 0u, value, size) == 0 ? 0 : -1;
}

int usb_glue_open(usb_ohci_card *card, uintptr_t entry_address, ohci_platform *platform)
{
    const RegRef *entry = (const RegRef *)entry_address;
    ohci_machine *m = NULL;
    uint8_t assigned[ADDRESSES_MAX * 20u];  /* PCIAssignedAddress: flags, bus, devfn, register, ... */
    uint32_t address[ADDRESSES_MAX], class_code, size, addresses, i;
    uint16_t command;

    for (i = 0u; i < USB_OHCI_CARDS; i++)
        if (machines[i].registers == NULL) {
            m = &machines[i];
            break;
        }
    if (m == NULL)
        return -1;
    for (i = 0u; i < 4u; i++)
        m->entry.word[i] = entry->word[i];
    if (property(entry, "class-code", &class_code, sizeof class_code, &size) != 0 || size != 4u
        || (class_code & 0x00FFFFFFu) != PCI_CLASS_OHCI)
        return -1;
    if (property(entry, "assigned-addresses", assigned, sizeof assigned, &size) != 0)
        return -1;
    addresses = size / 20u;
    for (i = 0u; i < addresses && assigned[i * 20u + 3u] != PCI_BAR0; i++)
        ;
    if (i >= addresses)
        return -1;
    if (property(entry, "AAPL,address", address, sizeof address, &size) != 0 || size / 4u <= i || address[i] == 0u)
        return -1;
    if (ExpMgrConfigReadWord(&m->entry, PCI_COMMAND, &command) != 0)
        return -1;
    m->command = command;
    if (ExpMgrConfigWriteWord(&m->entry, PCI_COMMAND,
                              (uint16_t)(command | PCI_COMMAND_MEMORY | PCI_COMMAND_MASTER)) != 0)
        return -1;
    m->registers = (volatile uint32_t *)(uintptr_t)address[i];
    m->has_interrupt = 0u;
    card->glue = m;
    platform->context = m;
    platform->read32 = register_read;
    platform->write32 = register_write;
    platform->sync = memory_sync;
    platform->delay_us = delay_us;
    return 0;
}

void usb_glue_close(usb_ohci_card *card, int removed)
{
    ohci_machine *m = (ohci_machine *)card->glue;
    if (removed == 0)       /* no more bus master cycles */
        (void)ExpMgrConfigWriteWord(&m->entry, PCI_COMMAND, (uint16_t)(m->command & ~PCI_COMMAND_MASTER));
    m->registers = NULL;
    card->glue = NULL;
}

/* ---- memory ---------------------------------------------------------------------------------------- */
usb_result usb_glue_dma_allocate(usb_ohci_card *card, uint32_t size, usb_dma_block *block)
{
    uint32_t pages = (size + PAGE - 1u) / PAGE, base = 0u, area = 0u, slot, i;
    uint32_t logical[BLOCK_PAGES_MAX], physical[BLOCK_PAGES_MAX];
    IOPreparation io;
    (void)card;

    for (slot = 0u; slot < BLOCKS_MAX && memory[slot].area != 0u; slot++)
        ;
    if (slot == BLOCKS_MAX || pages == 0u || pages > BLOCK_PAGES_MAX)
        return USB_ERR_NO_MEMORY;
    /* contiguous, global (the interrupt side sees it), resident; a guard page */
    if (CreateArea(CurrentKernelProcessID(), 0u, 0u, pages * PAGE, 0u, 2u, 1u, 0x33u, &base, &area) != 0)
        return USB_ERR_NO_MEMORY;
    io.options = 2u;                    /* kIOLogicalRanges */
    io.state = 0u;
    io.preparationID = 0u;
    io.addressSpace = CurrentAddressSpaceID();
    io.granularity = 0u;
    io.firstPrepared = 0u;
    io.lengthPrepared = 0u;
    io.mappingEntryCount = pages;
    io.logicalMapping = (uint32_t)(uintptr_t)logical;
    io.physicalMapping = (uint32_t)(uintptr_t)physical;
    io.rangeBase = base;
    io.rangeLength = pages * PAGE;
    if (PrepareMemoryForIO(&io) != 0) {
        (void)DeleteArea(area);
        return USB_ERR_NO_MEMORY;
    }
    __asm__ volatile("" : : "r"(logical), "r"(physical) : "memory");    /* filled by the call */
    for (i = 1u; i < pages; i++)
        if (physical[i] != physical[0] + i * PAGE) {
            (void)CheckpointIO(io.preparationID, 0u);
            (void)DeleteArea(area);
            return USB_ERR_NO_MEMORY;
        }
    memory[slot].area = area;
    memory[slot].preparation = io.preparationID;
    block->cpu = (uint8_t *)(uintptr_t)base;
    block->bus = physical[0];
    block->cookie = slot;
    return USB_OK;
}

void usb_glue_dma_free(usb_ohci_card *card, usb_dma_block *block)
{
    ohci_memory *entry;
    (void)card;
    if (block->cpu == NULL || block->cookie >= BLOCKS_MAX)
        return;
    entry = &memory[block->cookie];
    (void)CheckpointIO(entry->preparation, 0u);
    (void)DeleteArea(entry->area);
    entry->area = 0u;
    block->cpu = NULL;
}

/* ---- the interrupt ---------------------------------------------------------------------------------- */
/*
 * Secondary interrupt level, the family's only caller of NotifyKernelQueue there. p2: ohci_interrupt()'s
 * bits. One notification at a time (usb_mailbox.h); its second word is the mailbox. If posting fails the
 * mark is taken back so that the next interrupt posts again, and the server's poll finds this one: the
 * card's master enable stays off until then.
 */
static OSStatus secondary(void *p1, void *p2)
{
    usb_ohci_card *card = (usb_ohci_card *)p1;

    if (usb_mail_put(&card->mail, (uint32_t)(uintptr_t)p2) != 0
        && NotifyKernelQueue((uint32_t)card->queue, (void *)card->irq_value, (void *)&card->mail, NULL) != 0)
        (void)usb_mail_take(&card->mail);
    return 0;
}

/* InterruptSetMember in r3 and r4; returns 0 = handled, -1 = not ours. */
static int32_t interrupt_handler(uint32_t set, uint32_t member, void *refCon, uint32_t count);

/* Data, so the loader makes transition vectors: the kernel calls these. */
static const void *volatile handler_vector = (const void *)interrupt_handler;
static const void *volatile secondary_vector = (const void *)secondary;

static int32_t interrupt_handler(uint32_t set, uint32_t member, void *refCon, uint32_t count)
{
    usb_ohci_card *card = (usb_ohci_card *)refCon;
    uint32_t work;
    (void)set;
    (void)member;
    (void)count;
    work = ohci_interrupt(&card->hc);
    if (work == 0u)
        return -1;
    /* if this fails nothing is posted, and the server's poll finds the interrupt */
    (void)QueueSecondaryInterruptHandler(secondary_vector, NULL, card, (void *)(uintptr_t)work);
    return 0;
}

int usb_glue_interrupt_start(usb_ohci_card *card)
{
    ohci_machine *m = (ohci_machine *)card->glue;
    uint32_t ist[6], size, limit;
    const void *handler = NULL;
    void *refcon = NULL;

    if (property(&m->entry, "driver-ist", ist, sizeof ist, &size) != 0 || size < 8u)
        return -1;
    m->set = ist[0];                    /* member 0: the chip */
    m->member = ist[1];
    if (GetInterruptFunctions(m->set, m->member, &m->old_refcon, &m->old_handler, &m->enabler, &m->disabler) != 0)
        return -1;
    /* Elements for notifications from the secondary handler: at most one is outstanding, and one more for a
     * card slot taken again while its last one is still queued. Should this fail, every such notification is
     * dropped unless the server is waiting, and its poll does the work. */
    (void)AdjustKernelQueueSIHLimit((uint32_t)card->queue, 2, &limit);
    if (InstallInterruptFunctions(m->set, m->member, card, handler_vector, NULL, NULL) != 0)
        return -1;
    if (GetInterruptFunctions(m->set, m->member, &refcon, &handler, &m->enabler, &m->disabler) != 0)
        m->enabler = m->disabler = NULL;
    m->has_interrupt = 1u;
    if (m->enabler != NULL)
        (void)USBCallTVector((uintptr_t)m->enabler, m->set, m->member, (uintptr_t)card, 0u);
    return 0;
}

void usb_glue_interrupt_stop(usb_ohci_card *card)
{
    ohci_machine *m = (ohci_machine *)card->glue;
    if (m->has_interrupt == 0u)
        return;
    if (m->disabler != NULL)
        (void)USBCallTVector((uintptr_t)m->disabler, m->set, m->member, (uintptr_t)card, 0u);
    (void)InstallInterruptFunctions(m->set, m->member, m->old_refcon, m->old_handler, NULL, NULL);
    m->has_interrupt = 0u;
}

/* ---- driver description ---------------------------------------------------------------------------- */
typedef struct {
    uint32_t signature, version;
    struct { uint8_t name[32]; uint32_t version; } type;
    struct { uint32_t options; uint8_t name[32]; uint32_t reserved[8]; } runtime;
    struct { uint32_t count; struct { uint32_t category, type, version; } service; } services;
} DriverDescription;

/* The two names are both matched against the node's "name" and "compatible". The first is the vendor and
 * device of the card the project tests with; the second is Open Firmware's class name. */
const DriverDescription TheDriverDescription = {
    OSTYPE('p', 'd', 'e', 's'), 0u,
    { { 12, 'p', 'c', 'i', '1', '0', '4', '5', ',', 'c', '8', '6', '1' }, 0x01000000u },
    { 0x24u, { 15, 'p', 'c', 'i', 'c', 'l', 'a', 's', 's', ',', '0', 'c', '0', '3', '1', '0' }, { 0u } },
    { 1u, { USB_CATEGORY, OSTYPE('o', 'h', 'c', 'i'), 0x01000000u } }
};
