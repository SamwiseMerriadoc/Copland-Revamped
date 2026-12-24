/*
 * usb_mailbox.h: at most one notification outstanding per card.
 *
 * NotifyKernelQueue called from a secondary interrupt handler takes an element from the queue's own list,
 * which holds only as many as AdjustKernelQueueSIHLimit reserved, and gets it back when a WaitOnKernelQueue
 * takes the notification. With none left the kernel prints "Your preallocated SIH element list for
 * KernelQueue is exhausted" and drops it. (Read in D11E4's KernelCore: _scNotifyKernelQueue,
 * NotifyQueueSync, WaitOnQueueSync. A notification from a task uses an element of a system pool instead.)
 * A card can interrupt again long before the server's task reads its queue, so notifications are counted
 * here, in one word per card: 0, nothing outstanding; otherwise USB_MAIL_POSTED and the bits of the
 * interrupts.
 *
 * The order, which loses no interrupt:
 *   secondary handler: OR the bits and USB_MAIL_POSTED into the word, in one atomic step; post only if the
 *                      mark was not set before.
 *   server's task:     take the notification off the queue; THEN swap the word with 0; THEN handle the card.
 * An interrupt before the swap may post nothing: the handling that follows the swap reads the card after it
 * and covers it. An interrupt after the swap finds no mark and posts again. Handling first and swapping
 * afterwards would lose an interrupt that arrives in between.
 * The word is swapped only for a notification taken off the queue, never by the handling that the server
 * does from inside its own waits: otherwise a second notification would be queued behind the first.
 */
#ifndef COPLAND_USB_MAILBOX_H
#define COPLAND_USB_MAILBOX_H

#include <stdint.h>

#define USB_MAIL_POSTED 0x80000000u

#if defined(__powerpc__) && defined(__GNUC__)
/* Both return the word's previous value. */
static inline uint32_t usb_ppc_or(volatile uint32_t *word, uint32_t bits)
{
    uint32_t before, after;
    __asm__ volatile("1: lwarx %0,0,%2\n\tor %1,%0,%3\n\tstwcx. %1,0,%2\n\tbne- 1b"
                     : "=&r"(before), "=&r"(after) : "r"(word), "r"(bits) : "cr0", "memory");
    return before;
}

static inline uint32_t usb_ppc_swap(volatile uint32_t *word, uint32_t value)
{
    uint32_t before;
    __asm__ volatile("1: lwarx %0,0,%1\n\tstwcx. %2,0,%1\n\tbne- 1b"
                     : "=&r"(before) : "r"(word), "r"(value) : "cr0", "memory");
    return before;
}
#endif

#if defined(__powerpc__) && defined(__GNUC__) && !defined(USB_MAILBOX_HOST)
#define usb_atomic_or(word, bits)    usb_ppc_or(word, bits)
#define usb_atomic_swap(word, value) usb_ppc_swap(word, value)
#else
/* A host test supplies them. */
uint32_t usb_atomic_or(volatile uint32_t *word, uint32_t bits);
uint32_t usb_atomic_swap(volatile uint32_t *word, uint32_t value);
#endif

/* Secondary handler. Not 0: the caller posts the notification, and takes the word back if posting fails. */
static inline int usb_mail_put(volatile uint32_t *word, uint32_t bits)
{
    return (usb_atomic_or(word, bits | USB_MAIL_POSTED) & USB_MAIL_POSTED) == 0u;
}

/* Server's task, for a notification it has taken off its queue, before it handles the card. */
static inline uint32_t usb_mail_take(volatile uint32_t *word)
{
    return usb_atomic_swap(word, 0u) & ~USB_MAIL_POSTED;
}

#endif /* COPLAND_USB_MAILBOX_H */
