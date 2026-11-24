/*
 * copland_local_diag.h — Copland D11E4 Alpha Milestone A4 Non-Blocking Local Diagnostics
 * Decouples debug assertions & exception telemetry from blocking ESCC_A serial TLLNub traps
 * by writing structured records into a fixed, lock-safe circular memory ring buffer.
 */
#ifndef COPLAND_LOCAL_DIAG_H
#define COPLAND_LOCAL_DIAG_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

#define kLocalDiagMagic        0x4C444947U /* 'LDIG' */
#define kLocalDiagMaxEntries   64U
#define kLocalDiagMsgLen       48U

typedef enum LocalDiagSeverity {
    kDiagInfo      = 0,
    kDiagWarn      = 1,
    kDiagAssert    = 2,
    kDiagException = 3
} LocalDiagSeverity;

typedef struct LocalDiagRecord {
    uint32_t seq;
    uint32_t severity;
    uint32_t excCode;
    uint32_t pc;
    uint32_t lr;
    char     msg[kLocalDiagMsgLen];
} LocalDiagRecord;

typedef struct LocalDiagStats {
    uint32_t magic;
    uint32_t totalLogged;
    uint32_t droppedWrapped;
    uint32_t exceptionCount;
    uint32_t writeIndex;
} LocalDiagStats;

int32_t  LocalDiag_Init(void);
int32_t  LocalDiag_Log(uint32_t severity, const char *msg);
int32_t  LocalDiag_RecordException(uint32_t excCode, uint32_t pc, uint32_t lr, const char *tag);
uint32_t LocalDiag_FlushToBuffer(LocalDiagRecord *outBuf, uint32_t maxRecords);
int32_t  LocalDiag_GetStats(LocalDiagStats *outStats);

#endif /* COPLAND_LOCAL_DIAG_H */
