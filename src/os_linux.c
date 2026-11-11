/*
 * os_linux.c - Linux backend for the OS abstraction layer.
 *
 * Reads /proc/<pid>/stat. Mostly here so the watchdog can be developed
 * and demoed on a host; on a QNX target the same interface is served
 * by os_qnx.c.
 *
 * /proc/<pid>/stat layout (proc(5)): pid (comm) state ppid ...
 * comm may contain spaces and parens, so parse from the LAST ')'.
 * After it, token[0] is field 3 (state); utime is field 14,
 * stime field 15, rss (in pages) field 24.
 */
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "os.h"

struct qw_os {
    long page_kb;
    long ticks_per_sec;
};

qw_os *qw_os_open(void)
{
    qw_os *os = calloc(1, sizeof *os);
    if (!os)
        return NULL;
    os->page_kb = sysconf(_SC_PAGESIZE) / 1024;
    if (os->page_kb <= 0)
        os->page_kb = 4;
    os->ticks_per_sec = sysconf(_SC_CLK_TCK);
    if (os->ticks_per_sec <= 0)
        os->ticks_per_sec = 100;
    return os;
}

void qw_os_close(qw_os *os)
{
    free(os);
}

long qw_os_ticks_per_sec(void)
{
    long t = sysconf(_SC_CLK_TCK);
    return t > 0 ? t : 100;
}

static int parse_stat(const char *buf, qw_proc *out, long page_kb)
{
    const char *open_paren = strchr(buf, '(');
    const char *close_paren = strrchr(buf, ')');
    const char *p;
    char *end;
    long field;
    unsigned long long utime = 0, stime = 0;
    long rss_pages = 0;
    size_t nlen;

    if (!open_paren || !close_paren || close_paren < open_paren)
        return -1;
    nlen = (size_t)(close_paren - open_paren - 1);
    if (nlen >= QW_NAME_MAX)
        nlen = QW_NAME_MAX - 1;
    memcpy(out->name, open_paren + 1, nlen);
    out->name[nlen] = '\0';

    /* Walk fields 3..24 starting after ") ". Field 3 (state) is a
     * letter, not a number, so only pull values out of the numeric
     * fields we actually need. */
    p = close_paren + 1;
    for (field = 3; field <= 24; field++) {
        const char *start;
        while (*p == ' ')
            p++;
        if (!*p)
            return -1;
        start = p;
        while (*p && *p != ' ')
            p++;
        if (field == 14 || field == 15 || field == 24) {
            unsigned long long v = strtoull(start, &end, 10);
            if (end == start)
                return -1;
            if (field == 14)
                utime = v;
            else if (field == 15)
                stime = v;
            else
                rss_pages = (long)v;
        }
    }
    out->cpu_ticks = utime + stime;
    out->rss_kb = rss_pages > 0 ? (unsigned long)(rss_pages * page_kb) : 0;
    return 0;
}

static int read_proc_stat(pid_t pid, qw_proc *out, long page_kb)
{
    char path[64];
    char buf[2048];
    int fd;
    ssize_t n;

    snprintf(path, sizeof path, "/proc/%ld/stat", (long)pid);
    fd = open(path, O_RDONLY);
    if (fd < 0)
        return -1;
    n = read(fd, buf, sizeof buf - 1);
    close(fd);
    if (n <= 0)
        return -1;
    buf[n] = '\0';
    out->pid = pid;
    return parse_stat(buf, out, page_kb);
}

int qw_os_scan(qw_os *os, void (*cb)(const qw_proc *, void *), void *ctx)
{
    DIR *dir = opendir("/proc");
    struct dirent *de;

    if (!dir)
        return -1;
    while ((de = readdir(dir)) != NULL) {
        const char *s = de->d_name;
        char *end;
        long pid;
        qw_proc proc;

        if (!isdigit((unsigned char)s[0]))
            continue;
        pid = strtol(s, &end, 10);
        if (*end || pid <= 0)
            continue;
        if (read_proc_stat((pid_t)pid, &proc, os->page_kb) == 0)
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
