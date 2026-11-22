#include "copland_local_diag.h"
#include <stdio.h>
#include <string.h>

#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            fprintf(stderr, "CHECK FAILED (%s:%d): %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                        \
        }                                                                    \
    } while (0)

int main(void) {
    CHECK(LocalDiag_Init() == 0);
    for (uint32_t i = 0; i < 70; i++) {
        CHECK(LocalDiag_Log(kDiagInfo, "tick") == 0);
    }
    CHECK(LocalDiag_RecordException(0x0300U, 0x655ff2e4U, 0x655ff100U, "DSI_TEST") == 0);

    LocalDiagStats st;
    memset(&st, 0, sizeof(st));
    CHECK(LocalDiag_GetStats(&st) == 0);
    CHECK(st.magic == kLocalDiagMagic);
    CHECK(st.totalLogged == 71U);
    CHECK(st.droppedWrapped == 7U);
    CHECK(st.exceptionCount == 1U);

    LocalDiagRecord buf[64];
    uint32_t n = LocalDiag_FlushToBuffer(buf, 64);
    CHECK(n == 64U);
    CHECK(buf[63].excCode == 0x0300U);
    CHECK(strcmp(buf[63].msg, "DSI_TEST") == 0);

    printf("[HOST UNIT TEST PASS] LocalDiagnostics: logged=%u wrapped=%u exc=%u last=%s\n",
           st.totalLogged, st.droppedWrapped, st.exceptionCount, buf[63].msg);
    return 0;
}
