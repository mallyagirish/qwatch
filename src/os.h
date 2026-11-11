/*
 * os.h - the OS abstraction layer: everything qwatch needs from the
 * kernel, nothing more.
 *
 * Backends report raw counters (CPU ticks consumed, resident memory).
 * Turning tick deltas into a CPU percentage is the daemon's job, so
 * the portable core never has to know where the numbers came from.
 *
 *   os_linux.c - /proc backend (also handy for host-side development)
 *   os_qnx.c   - QNX backend: procfs + devctl (DCMD_PROC_*)
 *
 * Adding a backend = implementing these five functions.
 */
#ifndef QW_OS_H
#define QW_OS_H

#include "qwatch.h"

/* Raw per-process counters, straight from the kernel. */
typedef struct {
    pid_t pid;
    char name[QW_NAME_MAX];
    unsigned long long cpu_ticks;  /* user + system time, in units of
                                      qw_os_ticks_per_sec() */
    unsigned long rss_kb;
} qw_proc;

typedef struct qw_os qw_os;

qw_os *qw_os_open(void);
void qw_os_close(qw_os *os);

/* Invoke cb once for every process currently on the system. */
int qw_os_scan(qw_os *os, void (*cb)(const qw_proc *proc, void *ctx),
               void *ctx);

/* Clock ticks per second for qw_proc.cpu_ticks (1e9 on QNX: ns). */
long qw_os_ticks_per_sec(void);

/*
 * Politely stop a process, then insist: SIGTERM, wait up to grace_ms,
 * SIGKILL if it is still there. Returns 0 if the process is gone,
 * -1 on error. Never call this on your own pid; the daemon checks.
 */
int qw_os_terminate(pid_t pid, int grace_ms);

#endif /* QW_OS_H */
