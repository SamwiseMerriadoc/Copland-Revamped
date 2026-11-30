/*
 * cst_suite.c — CST in-guest test registry (Copland D11E4, Beta B3 "Piedmont").
 *
 * CST-01 and CST-02 are firmware (Open Firmware Forth) tests run by the host before boot
 * (tests/b3_stress_suite/firmware/cst_firmware.fs). CST-03 .. CST-15 run here, in order; the
 * order is part of the standard (later tests deliberately leave the riskiest probes for last).
 */
#include "cst.h"

const cst_test g_cst_tests[] = {
    { "CST-03", "Kernel areas: churn, exhaustion, recovery" },
    { "CST-04", "Task storm: 4 waves x 16 preemptive tasks, atomic contention" },
    { "CST-05", "IPC: ports, objects, 400 synchronous messages, timeouts" },
    { "CST-06", "Synchronization: event groups, kernel queues, CAS spinlock" },
    { "CST-07", "Timers, delays and software interrupts" },
    { "CST-08", "Exception handling robustness" },
    { "CST-09", "Memory access levels (RW/RO/excluded/use-after-free)" },
    { "CST-10", "Guard ranges, code protection, stack overflow containment" },
    { "CST-11", "Address-space isolation: cooperative space vs system areas" },
    { "CST-12", "Memory Manager, temporary memory and kernel pool exhaustion" },
    { "CST-13", "File system integrity and churn" },
    { "CST-14", "68K emulation and Mixed Mode round trips" },
    { "CST-15", "Blue Box (68K) access to protected memory" },
};
const int g_cst_test_count = (int)(sizeof g_cst_tests / sizeof g_cst_tests[0]);

cst_result cst_run_test(int index) {
    switch (index) {   /* compiled without jump tables (-fno-jump-tables): see build_guest.sh */
    case 0:  return cst03_area_churn();
    case 1:  return cst04_task_storm();
    case 2:  return cst05_ipc();
    case 3:  return cst06_sync();
    case 4:  return cst07_timers_swi();
    case 5:  return cst08_exceptions();
    case 6:  return cst09_access_levels();
    case 7:  return cst10_guards_code();
    case 8:  return cst11_isolation();
    case 9:  return cst12_memory_manager();
    case 10: return cst13_file_system();
    case 11: return cst14_mixed_mode();
    case 12: return cst15_bluebox_protection();
    default: return CST_SKIP;
    }
}
