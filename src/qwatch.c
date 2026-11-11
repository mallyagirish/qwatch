/*
 * qwatch - a tiny process watchdog for embedded targets.
 *
 * Samples every process on the system, works out who is hot, and
 * cries wolf only when a process stays hot: CPU or resident memory
 * over a configurable threshold for a configurable number of
 * consecutive samples. Events go to a JSON-lines log for the host
 * side (see qwatch-report) or for post-mortem debugging. Optionally
 * (--enforce) it also stops the offender.
 *
 * The watchdog itself is deliberately boring: one thread, no dynamic
 * behaviour beyond two small tables, a fixed scan interval, and a
 * footprint you can explain to a safety reviewer.
 */
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "qwatch.h"
#include "config.h"
#include "detector.h"
#include "events.h"
#include "os.h"

static volatile sig_atomic_t g_stop = 0;

static void on_signal(int sig)
{
    (void)sig;
    g_stop = 1;
}

static double mono_now(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec / 1e9;
}

static void sleep_ms(int ms)
{
    int left = ms;
    while (left > 0 && !g_stop) {
        int chunk = left > 50 ? 50 : left;
        struct timespec ts = { 0, chunk * 1000 * 1000 };
        nanosleep(&ts, NULL);
        left -= chunk;
    }
}

/* ---- event sink -------------------------------------------------- */

typedef struct {
    FILE *log;
    const qw_config *cfg;
    qw_os *os;
    int verbose;
} sink_t;

static void sink_write(sink_t *sink, const qw_event_rec *rec)
{
    char line[1024];
    if (qw_event_format(line, sizeof line, rec) < 0)
        return;
    fprintf(sink->log, "%s\n", line);
    fflush(sink->log);
    if (sink->verbose)
        fprintf(stderr, "%s\n", line);
}

static void on_det_event(const qw_det_event *ev, void *ctx)
{
    sink_t *sink = ctx;
    qw_event_rec rec;
    char bbuf[8];
    const char *type =
        ev->type == QW_EV_RUNAWAY ? "runaway_detected" :
        ev->type == QW_EV_CLEARED ? "runaway_cleared" :
                                    "process_exited";

    memset(&rec, 0, sizeof rec);
    rec.type = type;
    rec.ts = ev->event_ts;
    rec.has_proc = 1;
    rec.pid = ev->pid;
    rec.name = ev->name;
    rec.cpu_pct = ev->cpu_pct;
    rec.rss_kb = ev->rss_kb;
    rec.peak_cpu_pct = ev->peak_cpu_pct;
    rec.peak_rss_kb = ev->peak_rss_kb;
    rec.breach = ev->breach_mask
        ? qw_breach_str(ev->breach_mask, bbuf) : NULL;
    if (ev->type == QW_EV_EXITED)
        rec.detail = "process exited while runaway";
    sink_write(sink, &rec);

    if (ev->type == QW_EV_RUNAWAY && sink->cfg->enforce &&
        ev->pid != getpid()) {
        qw_event_rec arec;
        int rc = qw_os_terminate(ev->pid, sink->cfg->term_grace_ms);
        memset(&arec, 0, sizeof arec);
        arec.type = "action_taken";
        arec.ts = (long)time(NULL);
        arec.has_proc = 1;
        arec.pid = ev->pid;
        arec.name = ev->name;
        arec.cpu_pct = -1;
        arec.peak_cpu_pct = -1;
        arec.detail = rc == 0
            ? "terminated (SIGTERM, SIGKILL after grace if ignored)"
            : "termination failed";
        sink_write(sink, &arec);
    }
}

/* ---- per-round process table ------------------------------------- */

typedef struct {
    pid_t pid;
    char name[QW_NAME_MAX];
    unsigned long long ticks;
    double mono;
} prev_t;

typedef struct {
    prev_t *v;
    int n, cap;
} prev_table;

static void prev_push(prev_table *t, const qw_proc *p, double mono)
{
    prev_t *e;
    if (t->n == t->cap) {
        int ncap = t->cap ? t->cap * 2 : 64;
        prev_t *grown = realloc(t->v, (size_t)ncap * sizeof *grown);
        if (!grown)
            return;
        t->v = grown;
        t->cap = ncap;
    }
    e = &t->v[t->n++];
    e->pid = p->pid;
    snprintf(e->name, QW_NAME_MAX, "%s", p->name);
    e->name[QW_NAME_MAX - 1] = '\0';
    e->ticks = p->cpu_ticks;
    e->mono = mono;
}

static const prev_t *prev_find(const prev_table *t, pid_t pid)
{
    int i;
    for (i = 0; i < t->n; i++)
        if (t->v[i].pid == pid)
            return &t->v[i];
    return NULL;
}

/* scan results for one round */
typedef struct {
    qw_proc *v;
    int n, cap;
} proc_list;

static void collect_cb(const qw_proc *p, void *ctx)
{
    proc_list *l = ctx;
    if (l->n == l->cap) {
        int ncap = l->cap ? l->cap * 2 : 64;
        qw_proc *grown = realloc(l->v, (size_t)ncap * sizeof *grown);
        if (!grown)
            return;
        l->v = grown;
        l->cap = ncap;
    }
    l->v[l->n++] = *p;
}

/* ---- main --------------------------------------------------------- */

static void usage(const char *prog)
{
    fprintf(stderr,
        "usage: %s [-c config] [-o logfile] [--enforce|--no-enforce]\n"
        "          [-n rounds] [-v]\n"
        "  -c config   config file (default: built-in defaults)\n"
        "  -o logfile  event log (overrides config; '-' = stdout)\n"
        "  --enforce   terminate runaway processes\n"
        "  -n rounds   exit after this many scan rounds (0 = forever)\n"
        "  -v          echo events to stderr as well\n",
        prog);
}

int main(int argc, char **argv)
{
    qw_config cfg;
    const char *config_path = NULL;
    const char *log_override = NULL;
    int enforce_override = -1;
    int verbose = 0;
    long max_rounds = 0;
    int i;

    qw_config_defaults(&cfg);

    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-c") && i + 1 < argc) {
            config_path = argv[++i];
        } else if (!strcmp(argv[i], "-o") && i + 1 < argc) {
            log_override = argv[++i];
        } else if (!strcmp(argv[i], "--enforce")) {
            enforce_override = 1;
        } else if (!strcmp(argv[i], "--no-enforce")) {
            enforce_override = 0;
        } else if (!strcmp(argv[i], "-n") && i + 1 < argc) {
            max_rounds = strtol(argv[++i], NULL, 10);
        } else if (!strcmp(argv[i], "-v")) {
            verbose = 1;
        } else {
            usage(argv[0]);
            return 2;
        }
    }

    if (config_path) {
        char err[256];
        if (qw_config_load(&cfg, config_path, err, sizeof err) != 0) {
            fprintf(stderr, "qwatch: %s\n", err);
            return 2;
        }
    }
    if (log_override) {
        if (strlen(log_override) >= sizeof cfg.log_path) {
            fprintf(stderr, "qwatch: log path too long\n");
            return 2;
        }
        strcpy(cfg.log_path, log_override);
    }
    if (enforce_override >= 0)
        cfg.enforce = enforce_override;

    {
        struct sigaction sa;
        qw_os *os;
        qw_detector *det;
        sink_t sink;
        FILE *log;
        prev_table prev = { NULL, 0, 0 };
        long round = 0;
        char detail[160];

        memset(&sa, 0, sizeof sa);
        sa.sa_handler = on_signal;
        sigaction(SIGINT, &sa, NULL);
        sigaction(SIGTERM, &sa, NULL);

        os = qw_os_open();
        if (!os) {
            fprintf(stderr, "qwatch: cannot initialise OS backend\n");
            return 1;
        }

        if (!strcmp(cfg.log_path, "-")) {
            log = stdout;
        } else {
            log = fopen(cfg.log_path, "a");
            if (!log) {
                fprintf(stderr, "qwatch: cannot open log %s\n",
                        cfg.log_path);
                qw_os_close(os);
                return 1;
            }
        }

        sink.log = log;
        sink.cfg = &cfg;
        sink.os = os;
        sink.verbose = verbose;
        det = qw_detector_new(&cfg, on_det_event, &sink);
        if (!det) {
            fprintf(stderr, "qwatch: out of memory\n");
            return 1;
        }

        {
            qw_event_rec rec;
            memset(&rec, 0, sizeof rec);
            rec.type = "watchdog_started";
            rec.ts = (long)time(NULL);
            rec.cpu_pct = -1;
            rec.peak_cpu_pct = -1;
            snprintf(detail, sizeof detail,
                     "interval %d ms, cpu >= %.0f%%, mem >= %lu KiB, "
                     "sustain %d samples, enforce %s",
                     cfg.interval_ms, cfg.cpu_threshold_pct,
                     cfg.mem_threshold_kb, cfg.sustain_samples,
                     cfg.enforce ? "on" : "off");
            rec.detail = detail;
            sink_write(&sink, &rec);
        }

        while (!g_stop) {
            proc_list procs = { NULL, 0, 0 };
            prev_table cur = { NULL, 0, 0 };
            pid_t *live = NULL;
            int nlive = 0;
            double now_mono = mono_now();
            long now = (long)time(NULL);
            long hz = qw_os_ticks_per_sec();
            int j;

            if (qw_os_scan(os, collect_cb, &procs) != 0) {
                fprintf(stderr, "qwatch: scan failed\n");
                free(procs.v);
                break;
            }
            live = malloc(sizeof(pid_t) * (size_t)(procs.n ? procs.n : 1));
            for (j = 0; j < procs.n; j++) {
                const qw_proc *p = &procs.v[j];
                const prev_t *before;
                qw_sample s;

                prev_push(&cur, p, now_mono);
                if (!qw_config_watched(&cfg, p->name))
                    continue;
                before = prev_find(&prev, p->pid);
                memset(&s, 0, sizeof s);
                s.pid = p->pid;
                snprintf(s.name, QW_NAME_MAX, "%s", p->name);
                s.rss_kb = p->rss_kb;
                if (before && !strcmp(before->name, p->name) &&
                    now_mono - before->mono > 0.001) {
                    double dt = now_mono - before->mono;
                    double busy = (double)(p->cpu_ticks - before->ticks) /
                                  (double)hz;
                    s.cpu_pct = 100.0 * busy / dt;
                } else {
                    s.cpu_pct = -1;  /* no baseline yet */
                }
                qw_detector_update(det, &s, now);
                if (live)
                    live[nlive++] = p->pid;
            }
            qw_detector_sweep(det, live, nlive, now);

            free(live);
            free(procs.v);
            free(prev.v);
            prev = cur;

            round++;
            if (max_rounds > 0 && round >= max_rounds)
                break;
            sleep_ms(cfg.interval_ms);
        }

        {
            qw_event_rec rec;
            memset(&rec, 0, sizeof rec);
            rec.type = "watchdog_stopped";
            rec.ts = (long)time(NULL);
            rec.cpu_pct = -1;
            rec.peak_cpu_pct = -1;
            rec.detail = g_stop ? "signal received" : "round limit reached";
            sink_write(&sink, &rec);
        }

        free(prev.v);
        qw_detector_free(det);
        if (log != stdout)
            fclose(log);
        qw_os_close(os);
    }
    return 0;
}
