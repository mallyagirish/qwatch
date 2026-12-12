/*
 * os_qnx.c - QNX backend for the OS abstraction layer.
 *
 * Written against the documented QNX procfs interface (QNX Neutrino
 * Programmer's Guide, "Controlling processes via the /proc
 * filesystem" and "Finding out information about the process"):
 *
 *   - /proc/<pid>            one directory per process
 *   - /proc/<pid>/cmdline    NUL-separated argument list
 *   - /proc/<pid>/as         address-space file; the fd you devctl()
 *   - DCMD_PROC_TIDSTATUS    per-thread status (debug_thread_t,
 *                            a.k.a. procfs_status); its sutime field
 *                            is the thread's user+system CPU time
 *   - DCMD_PROC_MAPINFO      memory segment list (procfs_mapinfo)
 *   - DCMD_PROC_MAPDEBUG_BASE  debug base info incl. executable path
 *
 * CPU ticks on this backend are nanoseconds (sutime summed over all
 * threads), so qw_os_ticks_per_sec() returns 1e9 and the daemon's
 * portable percentage math works unchanged.
 *
 * RSS is approximated by summing mapped segment sizes from
 * DCMD_PROC_MAPINFO. That counts everything mapped (text, heap,
 * stacks, shared libraries), so it reads higher than a strict
 * resident figure. For threshold-based runaway detection that is the
 * safe direction to err in, but see PORTING.md: if finer accounting
 * is wanted, DCMD_PROC_PAGEDATA is the documented next step.
 *
 * VERIFY ON TARGET (could not be compiled without the SDP):
 *   - header/struct details in <sys/procfs.h> for procfs_status,
 *     procfs_mapinfo, procfs_debuginfo and the DCMD_PROC_* names
 *   - that procfs_status.sutime is reported in nanoseconds
 *   - the TIDSTATUS iteration protocol below (ask for a tid, get the
 *     next existing tid back, ESRCH when you run off the end)
 *   - the MAPINFO walk (seed iaddr, advance past each segment)
 *
 * This file is empty unless built with the QNX toolchain; the Linux
 * build uses os_linux.c instead.
 */
#if defined(__QNX__) || defined(__QNXNTO__)

#include <devctl.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/procfs.h>

#include "os.h"

struct qw_os {
    int unused;
};

qw_os *qw_os_open(void)
{
    return calloc(1, sizeof(struct qw_os));
}

void qw_os_close(qw_os *os)
{
    free(os);
}

long qw_os_ticks_per_sec(void)
{
    return 1000000000L;  /* sutime is nanoseconds */
}

/* Process name from /proc/<pid>/cmdline argv[0], basename only. */
static int name_from_cmdline(pid_t pid, char *name, size_t len)
{
    char path[64];
    char buf[256];
    int fd;
    ssize_t n;
    char *base;

    snprintf(path, sizeof path, "/proc/%ld/cmdline", (long)pid);
    fd = open(path, O_RDONLY);
    if (fd < 0)
        return -1;
    n = read(fd, buf, sizeof buf - 1);
    close(fd);
    if (n <= 0)
        return -1;
    buf[n] = '\0';  /* argv[0] ends at the first NUL */
    base = strrchr(buf, '/');
    snprintf(name, len, "%s", base ? base + 1 : buf);
    return name[0] ? 0 : -1;
}

/* Sum of per-thread user+system CPU time, in nanoseconds. */
static int cpu_time_ns(int as_fd, unsigned long long *out)
{
    procfs_status st;
    int tid = 1;
    unsigned long long total = 0;

    for (;;) {
        memset(&st, 0, sizeof st);
        st.tid = tid;
        /* devctl() returns EOK (0) on success, ESRCH past the end */
        if (devctl(as_fd, DCMD_PROC_TIDSTATUS, &st, sizeof st,
                   NULL) != 0)
            break;
        total += (unsigned long long)st.sutime;
        if (st.tid < tid)  /* should not happen; avoid looping */
            break;
        tid = st.tid + 1;
    }
    *out = total;
    return 0;
}

/* Sum of mapped segment sizes, in KiB. Approximation of RSS.
 * DCMD_PROC_MAPINFO is __DIOF: the buffer is an output array of
 * procfs_mapinfo entries (one per segment), and the devctl info
 * value returns how many entries were filled. Seeding vaddr and
 * walking segment-by-segment does not work -- the input is never
 * passed to the kernel, so every call returns the first segment. */
static int mapped_kb(int as_fd, unsigned long *out)
{
    size_t cap = 256;
    procfs_mapinfo *mi;
    unsigned long long total = 0;
    int count = 0;
    int i;

    for (;;) {
        mi = malloc(cap * sizeof *mi);
        if (!mi)
            return -1;
        if (devctl(as_fd, DCMD_PROC_MAPINFO, mi,
                   (int)(cap * sizeof *mi), &count) != 0) {
            free(mi);
            return -1;
        }
        if (count < (int)cap)
            break;
        free(mi);
        cap *= 2;
        if (cap > 65536)
            return -1;
    }
    for (i = 0; i < count; i++)
        total += (unsigned long long)mi[i].size;
    free(mi);
    *out = (unsigned long)(total / 1024);
    return 0;
}

static int read_one(pid_t pid, qw_proc *out)
{
    char path[64];
    int fd;
    unsigned long long ticks = 0;
    unsigned long kb = 0;

    out->pid = pid;
    if (name_from_cmdline(pid, out->name, sizeof out->name) != 0)
        snprintf(out->name, sizeof out->name, "pid-%ld", (long)pid);

    snprintf(path, sizeof path, "/proc/%ld/as", (long)pid);
    fd = open(path, O_RDONLY);
    if (fd < 0)
        return -1;
    cpu_time_ns(fd, &ticks);
    mapped_kb(fd, &kb);
    close(fd);

    out->cpu_ticks = ticks;
    out->rss_kb = kb;
    return 0;
}

int qw_os_scan(qw_os *os, void (*cb)(const qw_proc *, void *), void *ctx)
{
    DIR *dir;
    struct dirent *de;

    (void)os;
    dir = opendir("/proc");
    if (!dir)
        return -1;
    while ((de = readdir(dir)) != NULL) {
        char *end;
        long pid;
        qw_proc proc;

        pid = strtol(de->d_name, &end, 10);
        if (end == de->d_name || *end || pid <= 0)
            continue;
        if (read_one((pid_t)pid, &proc) == 0)
            cb(&proc, ctx);
    }
    closedir(dir);
    return 0;
}

int qw_os_terminate(pid_t pid, int grace_ms)
{
    int waited = 0;

    if (kill(pid, SIGTERM) != 0 && errno != ESRCH)
        return -1;
    while (waited < grace_ms) {
        struct timespec ts = { 0, 25 * 1000 * 1000 };
        if (kill(pid, 0) != 0 && errno == ESRCH)
            return 0;
        nanosleep(&ts, NULL);
        waited += 25;
    }
    if (kill(pid, 0) != 0 && errno == ESRCH)
        return 0;
    if (kill(pid, SIGKILL) != 0 && errno != ESRCH)
        return -1;
    return 0;
}

#endif /* __QNX__ */
