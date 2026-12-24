/*
 * test_sdkworker.c -- CTest for the developer kit's worker sample: what it makes of the status of a wait
 * on its kernel queue (sdk/samples/worker/worker_wait.h). Asset-free.
 */
#include "../../sdk/samples/worker/worker_wait.h"

#include <stdio.h>

static int failures;
#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);      \
            failures++;                                                          \
        }                                                                        \
    } while (0)

int main(void)
{
    CHECK(worker_wait(0) == kWorkerEnded);
    CHECK(worker_wait(-2401) == kWorkerNotYet); /* a wait that does not block, empty queue */
    CHECK(worker_wait(-2415) == kWorkerNotYet); /* a timed wait that ran out */
    CHECK(worker_wait(-2402) == kWorkerFailed);
    CHECK(worker_wait(-2417) == kWorkerFailed);
    CHECK(worker_wait(-50) == kWorkerFailed);
    CHECK(worker_wait(1) == kWorkerFailed);
    if (failures) {
        fprintf(stderr, "test_sdkworker: %d failure(s)\n", failures);
        return 1;
    }
    printf("test_sdkworker: all checks passed\n");
    return 0;
}
