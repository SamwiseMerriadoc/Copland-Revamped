/*
 * copland_local_diag.c — Freestanding C99 Non-Blocking Local Ring-Buffer Diagnostics
 * Zero blocking I/O, zero dynamic allocation, PowerPC 601 & host unit-test verified.
 */
#include "copland_local_diag.h"

static LocalDiagRecord gRing[kLocalDiagMaxEntries];
static LocalDiagStats  gStats;

static void CopyStrBounded(char *dst, const char *src, uint32_t cap) {
    if (!dst || cap == 0U) return;
    uint32_t i = 0U;
    if (src) {
        while (i + 1U < cap && src[i] != '\0') {
            dst[i] = src[i];
            i++;
        }
    }
    dst[i] = '\0';
}

int32_t LocalDiag_Init(void) {
    gStats.magic          = kLocalDiagMagic;
    gStats.totalLogged    = 0U;
    gStats.droppedWrapped = 0U;
    gStats.exceptionCount = 0U;
    gStats.writeIndex     = 0U;
    for (uint32_t i = 0U; i < kLocalDiagMaxEntries; i++) {
        gRing[i].seq = 0U;
        gRing[i].severity = 0U;
        gRing[i].excCode = 0U;
        gRing[i].pc = 0U;
        gRing[i].lr = 0U;
        gRing[i].msg[0] = '\0';
    }
    return 0;
}

static int32_t AppendRecord(uint32_t severity, uint32_t excCode, uint32_t pc, uint32_t lr, const char *msg) {
    if (gStats.magic != kLocalDiagMagic) {
        (void)LocalDiag_Init();
    }
    uint32_t slot = gStats.writeIndex % kLocalDiagMaxEntries;
    if (gStats.totalLogged >= kLocalDiagMaxEntries) {
        gStats.droppedWrapped++;
    }
    gStats.totalLogged++;
    if (severity == (uint32_t)kDiagException) {
        gStats.exceptionCount++;
    }
    gRing[slot].seq      = gStats.totalLogged;
    gRing[slot].severity = severity;
    gRing[slot].excCode  = excCode;
    gRing[slot].pc       = pc;
    gRing[slot].lr       = lr;
    CopyStrBounded(gRing[slot].msg, msg, kLocalDiagMsgLen);
    gStats.writeIndex = (slot + 1U) % kLocalDiagMaxEntries;
    return 0;
}

int32_t LocalDiag_Log(uint32_t severity, const char *msg) {
    return AppendRecord(severity, 0U, 0U, 0U, msg);
}

int32_t LocalDiag_RecordException(uint32_t excCode, uint32_t pc, uint32_t lr, const char *tag) {
    return AppendRecord((uint32_t)kDiagException, excCode, pc, lr, tag);
}

uint32_t LocalDiag_FlushToBuffer(LocalDiagRecord *outBuf, uint32_t maxRecords) {
    if (!outBuf || maxRecords == 0U || gStats.magic != kLocalDiagMagic) {
        return 0U;
    }
    uint32_t available = (gStats.totalLogged < kLocalDiagMaxEntries) ? gStats.totalLogged : kLocalDiagMaxEntries;
    uint32_t toCopy = (available < maxRecords) ? available : maxRecords;
    uint32_t start = (gStats.totalLogged < kLocalDiagMaxEntries) ? 0U : gStats.writeIndex;
    for (uint32_t i = 0U; i < toCopy; i++) {
        outBuf[i] = gRing[(start + i) % kLocalDiagMaxEntries];
    }
    return toCopy;
}

int32_t LocalDiag_GetStats(LocalDiagStats *outStats) {
    if (!outStats) return -50;
    *outStats = gStats;
    return 0;
}
