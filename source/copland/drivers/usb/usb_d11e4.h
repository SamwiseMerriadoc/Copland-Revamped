/*
 * usb_d11e4.h: the D11E4 declarations the USB family's three fragments share. Signatures are the DDK 0.4
 * headers' (8-byte times are passed and returned by address or as two words); the libraries are named in
 * config/pef/usb_*.json and were checked against what the D11E4 fragments export.
 */
#ifndef COPLAND_USB_D11E4_H
#define COPLAND_USB_D11E4_H

#include <stddef.h>
#include <stdint.h>

#include "usb_plugin.h"

typedef int32_t OSStatus;
typedef struct RegRef { uint32_t word[4]; } RegRef;             /* NameRegistry RegEntryRef */
typedef struct UTime { uint32_t hi, lo; } UTime;               /* AbsoluteTime */
typedef struct KNotification { uint32_t eventGroup, eventMask, swi, queue; void *p1, *p2; } KNotification;

#define OSTYPE(a, b, c, d) \
    (((uint32_t)(a) << 24) | ((uint32_t)(b) << 16) | ((uint32_t)(c) << 8) | (uint32_t)(d))

#define USB_CATEGORY        OSTYPE('u', 's', 'b', '-')
#define USB_SERVER_NODE     "USBServer"         /* registry entry with the server's object, "call-me" */
#define USB_KSEND_BY_VALUE  2u
#define USB_FOREVER         0x7FFFFFFF
#define USB_PLUGIN_SYMBOL   "\026ThePluginDispatchTable"
#define USB_OPTIONS_TASK    0x6007u             /* as PowerServer's task */

/* Kernel */
extern OSStatus CreatePort(uint32_t options, uint32_t *port);
extern OSStatus CreateObject(uint32_t port, void *refcon, uint32_t options, uint32_t *object);
extern OSStatus CreateKernelQueue(uint32_t options, uint32_t *queue);
extern OSStatus WaitOnKernelQueue(uint32_t queue, void **p1, void **p2, void **p3, int32_t timeOut);
extern OSStatus NotifyKernelQueue(uint32_t queue, void *p1, void *p2, void *p3);
extern OSStatus AdjustKernelQueueSIHLimit(uint32_t queue, int32_t amount, uint32_t *newLimit);
extern OSStatus ReceiveMessageAsync(uint32_t port, uint32_t types, void *mcb, void *buffer, uint32_t size,
                                    uint32_t options, const KNotification *notification, uint32_t *receiveID);
extern OSStatus ReplyToMessage(uint32_t message, OSStatus status, const void *reply, uint32_t replySize);
extern OSStatus SendMessageSync(uint32_t object, uint32_t type, const void *contents, uint32_t size,
                                void *reply, uint32_t *replySize, uint32_t options, int32_t timeOut);
extern OSStatus SendMessageAsync(uint32_t object, uint32_t type, const void *contents, uint32_t size,
                                 void *reply, uint32_t replyBufferSize, uint32_t options,
                                 const KNotification *notification, uint32_t *replySize, uint32_t *message);
extern OSStatus CreateTask(uint32_t name, uint32_t process, const void *entry, void *parameter, void *stack,
                           uint32_t stackSize, const void *notification, uint32_t options, uint32_t *task);
extern uint32_t CurrentKernelProcessID(void);
extern OSStatus GetObjectInformation(uint32_t object, uint32_t *port, void **refcon);
extern OSStatus GetPortInformation(uint32_t port, uint32_t version, void *information);
extern uint32_t CurrentAddressSpaceID(void);
extern OSStatus CreateArea(uint32_t process, uint32_t a2, uint32_t a3, uint32_t length, uint32_t a5, uint32_t a6,
                           uint32_t a7, uint32_t options, uint32_t *base, uint32_t *area);
extern OSStatus DeleteArea(uint32_t area);
extern OSStatus PrepareMemoryForIO(void *table);
extern OSStatus CheckpointIO(uint32_t preparation, uint32_t options);
extern OSStatus QueueSecondaryInterruptHandler(const void *handler, const void *exceptionHandler, void *p1,
                                               void *p2);
extern OSStatus DelayFor(int32_t duration);             /* > 0 milliseconds, < 0 microseconds */
/* Timing */
extern void    UpTime(UTime *now);
extern int32_t AbsoluteDeltaToDuration(uint32_t leftHi, uint32_t leftLo, uint32_t rightHi, uint32_t rightLo);
/* NameRegistryLib */
extern OSStatus RegCreateEntry(uint32_t txn, const RegRef *parent, const char *path, uint32_t options,
                               RegRef *entry);
extern OSStatus RegDeleteEntry(uint32_t txn, const RegRef *entry, uint32_t options);
extern OSStatus RegLookupEntry(uint32_t txn, const RegRef *root, const char *path, RegRef *entry);
extern OSStatus RegCreateProperty(uint32_t txn, const RegRef *entry, const char *name, const void *value,
                                  uint32_t size, uint32_t options, void *instance);
extern OSStatus RegGetProperty(uint32_t txn, const RegRef *entry, const char *name, uint32_t instance,
                               void *value, uint32_t *size);
extern uint8_t  RegEntryRefIsEqual(const RegRef *a, const RegRef *b);
/* Pools */
extern void    *PoolAllocateResident(uint32_t size, uint8_t clear);
extern OSStatus PoolDeallocate(void *address);

#endif /* COPLAND_USB_D11E4_H */
