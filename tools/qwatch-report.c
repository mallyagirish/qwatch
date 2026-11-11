/*
 * qwatch-report - turn a qwatch JSON-lines event log into a readable
 * incident summary. This is the host half of qwatch: the target writes
 * compact JSONL (over a serial line, a filesystem, wherever), and the
 * developer reads this.
 *
 * usage: qwatch-report [-v] [logfile ...]
 * With no files, reads qwatch.jsonl. -v also lists every event.
 *
 * The parser is intentionally forgiving: it pulls the fields it knows
 * out of each line and ignores the rest, so logs from older or newer
 * qwatch builds still summarise.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- tiny JSON field extraction ---------------------------------- */

static int json_str(const char *line, const char *key, char *out,
                    size_t outlen)
{
    char pat[64];
    const char *p;
    size_t n = 0;

    snprintf(pat, sizeof pat, "\"%s\":\"", key);
    p = strstr(line, pat);
    if (!p)
        return -1;
    p += strlen(pat);
    while (*p && *p != '"') {
        char c = *p++;
        if (c == '\\' && *p)
            c = *p++;
        if (n + 1 < outlen)
            out[n++] = c;
    }
    out[n] = '\0';
    return 0;
}

static int json_num(const char *line, const char *key, double *out)
{
    char pat[64];
    const char *p;
    char *end;

    snprintf(pat, sizeof pat, "\"%s\":", key);
    p = strstr(line, pat);
    if (!p)
        return -1;
    p += strlen(pat);
    *out = strtod(p, &end);
    return end == p ? -1 : 0;
}

/* "2026-11-11T20:15:03Z" -> epoch seconds (days-from-civil). */
static long ts_to_epoch(const char *s)
{
    int y, mo, d, h, mi, sec;
    long era, yoe, doy, doe, days;

    if (sscanf(s, "%d-%d-%dT%d:%d:%d", &y, &mo, &d, &h, &mi, &sec) != 6)
        return -1;
    era = (y >= 0 ? y : y - 399) / 400;
    yoe = y - era * 400;
    doy = (153 * (mo + (mo > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    days = era * 146097 + doe - 719468;
    return days * 86400 + h * 3600 + mi * 60 + sec;
}

/* ---- incidents ---------------------------------------------------- */

typedef struct {
    long pid;
    char name[64];
    char detected_ts[32];
    long detected_epoch;
    long end_epoch;          /* -1 while still open */
    char outcome[48];        /* "cleared", "exited", "terminated", "" */
    double peak_cpu;
    unsigned long peak_rss_kb;
} incident;

static incident *g_inc;
static int g_ninc, g_capinc;

static incident *incident_new(long pid, const char *name,
                              const char *ts, long epoch)
{
    incident *in;
    if (g_ninc == g_capinc) {
        int ncap = g_capinc ? g_capinc * 2 : 16;
        incident *grown = realloc(g_inc, (size_t)ncap * sizeof *grown);
        if (!grown)
            return NULL;
        g_inc = grown;
        g_capinc = ncap;
    }
    in = &g_inc[g_ninc++];
    memset(in, 0, sizeof *in);
    in->pid = pid;
    snprintf(in->name, sizeof in->name, "%s", name);
    snprintf(in->detected_ts, sizeof in->detected_ts, "%s", ts);
    in->detected_epoch = epoch;
    in->end_epoch = -1;
    return in;
}

static incident *incident_open(long pid)
{
    int i;
    for (i = g_ninc - 1; i >= 0; i--)
        if (g_inc[i].pid == pid && g_inc[i].end_epoch < 0)
            return &g_inc[i];
    return NULL;
}

static void fmt_dur(long secs, char *buf, size_t len)
{
    if (secs < 0)
        snprintf(buf, len, "?");
    else if (secs < 60)
        snprintf(buf, len, "%lds", secs);
    else if (secs < 3600)
        snprintf(buf, len, "%ldm %02lds", secs / 60, secs % 60);
    else
        snprintf(buf, len, "%ldh %02ldm", secs / 3600, (secs % 3600) / 60);
}

static void fmt_rss(unsigned long kb, char *buf, size_t len)
{
    if (kb >= 1024 * 1024)
        snprintf(buf, len, "%.1f GiB", kb / 1048576.0);
    else if (kb >= 1024)
        snprintf(buf, len, "%.1f MiB", kb / 1024.0);
    else
        snprintf(buf, len, "%lu KiB", kb);
}

/* ---- per-file processing ------------------------------------------ */

static void process_file(const char *path, int verbose, long *sessions)
{
    FILE *f = fopen(path, "r");
    char line[2048];

    if (!f) {
        fprintf(stderr, "qwatch-report: cannot open %s\n", path);
        exit(1);
    }
    printf("== %s\n", path);
    while (fgets(line, sizeof line, f)) {
        char type[48], ts[32], name[64], detail[128];
        double pid_d, cpu, rss, pcpu, prss;
        long pid = -1, epoch;

        if (json_str(line, "event", type, sizeof type) != 0)
            continue;
        if (json_str(line, "ts", ts, sizeof ts) != 0)
            ts[0] = '\0';
        epoch = ts_to_epoch(ts);
        name[0] = '\0';
        detail[0] = '\0';
        json_str(line, "name", name, sizeof name);
        json_str(line, "detail", detail, sizeof detail);
        if (json_num(line, "pid", &pid_d) == 0)
            pid = (long)pid_d;
        cpu = -1; rss = 0; pcpu = -1; prss = 0;
        json_num(line, "cpu_pct", &cpu);
        json_num(line, "rss_kb", &rss);
        json_num(line, "peak_cpu_pct", &pcpu);
        json_num(line, "peak_rss_kb", &prss);

        if (verbose)
            printf("  %s  %-18s %s %s\n", ts, type, name, detail);

        if (!strcmp(type, "watchdog_started")) {
            (*sessions)++;
        } else if (!strcmp(type, "runaway_detected")) {
            incident *in = incident_new(pid, name, ts, epoch);
            if (in) {
                in->peak_cpu = pcpu >= 0 ? pcpu : cpu;
                in->peak_rss_kb = (unsigned long)(prss > 0 ? prss : rss);
            }
        } else if (!strcmp(type, "runaway_cleared") ||
                   !strcmp(type, "process_exited")) {
            incident *in = incident_open(pid);
            if (in) {
                in->end_epoch = epoch;
                snprintf(in->outcome, sizeof in->outcome, "%s",
                         type[8] == 'c' ? "cleared" : "exited");
                if (pcpu > in->peak_cpu)
                    in->peak_cpu = pcpu;
                if ((unsigned long)prss > in->peak_rss_kb)
                    in->peak_rss_kb = (unsigned long)prss;
            }
        } else if (!strcmp(type, "action_taken")) {
            incident *in = incident_open(pid);
            if (in) {
                in->end_epoch = epoch;
                snprintf(in->outcome, sizeof in->outcome, "terminated");
            }
        }
    }
    fclose(f);
}

int main(int argc, char **argv)
{
    int verbose = 0;
    int i, first = 1;
    long sessions = 0;
    long total_runaway = 0;

    for (i = 1; i < argc; i++)
        if (!strcmp(argv[i], "-v"))
            verbose = 1;

    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-v"))
            continue;
        process_file(argv[i], verbose, &sessions);
        first = 0;
    }
    if (first)
        process_file("qwatch.jsonl", verbose, &sessions);

    printf("\n%d incident(s), %ld watchdog session(s)\n",
           g_ninc, sessions);
    if (g_ninc == 0) {
        printf("Nothing ran away. Good day on the target.\n");
        return 0;
    }
    printf("\nINCIDENTS\n");
    for (i = 0; i < g_ninc; i++) {
        incident *in = &g_inc[i];
        char dur[32], rssbuf[32];
        long d = in->end_epoch >= 0 && in->detected_epoch >= 0
                     ? in->end_epoch - in->detected_epoch : -1;
        fmt_dur(d, dur, sizeof dur);
        fmt_rss(in->peak_rss_kb, rssbuf, sizeof rssbuf);
        if (d > 0)
            total_runaway += d;
        printf("  %s (pid %ld)\n", in->name, in->pid);
        printf("    detected  %s\n", in->detected_ts);
        printf("    outcome   %s",
               in->end_epoch >= 0 ? in->outcome : "still open at end of log");
        if (in->end_epoch >= 0)
            printf(" after %s flagged as runaway", dur);
        printf("\n");
        printf("    peak cpu  %.1f%%   peak rss  %s\n",
               in->peak_cpu, rssbuf);
    }
    {
        char dur[32];
        fmt_dur(total_runaway, dur, sizeof dur);
        printf("\nTotal time flagged runaway: %s\n", dur);
    }
    free(g_inc);
    return 0;
}
