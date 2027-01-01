/*
 * alert.h — cstd's CST-15 (ii) screen check: the port of check_cst15_alert() in
 * tests/b3_stress_suite/run_cst.py.
 */
#ifndef CSTD_ALERT_H
#define CSTD_ALERT_H

#include <coplandhost/screenio.h>

/* Appends its record (the JSON object run_cst.py stores) to record and returns 0, or -1 when no picture
 * could be had. */
int screen_check_alert(ch_screenio *s, ch_buf *record);

#endif /* CSTD_ALERT_H */
