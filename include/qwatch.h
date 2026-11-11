/*
 * qwatch.h - shared types for the qwatch process watchdog.
 */
#ifndef QWATCH_H
#define QWATCH_H

#include <sys/types.h>

#define QW_NAME_MAX 64

/*
 * One observation of one process.
 *
 * cpu_pct is expressed as a percentage of a single core, the way top(1)
 * reports it in Irix mode: a single-threaded process spinning flat out
 * reads ~100, a process busy on four cores reads ~400. A value of -1
 * means "unknown" (first sighting, no baseline to diff against yet).
 */
typedef struct {
    pid_t pid;
    char name[QW_NAME_MAX];
    double cpu_pct;
    unsigned long rss_kb;
} qw_sample;

/* Which thresholds a sample is breaching (bitmask). */
#define QW_BREACH_CPU 0x1
#define QW_BREACH_MEM 0x2

/* "cpu", "mem", "cpu+mem" or "" for a mask. Buffer must hold 8 bytes. */
const char *qw_breach_str(int mask, char buf[8]);

#endif /* QWATCH_H */
