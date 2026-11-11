/*
 * events.h - JSON-lines event formatting.
 *
 * Every event qwatch emits is one JSON object on one line, so the log
 * can be tailed, grepped, shipped over a serial console, or fed to
 * qwatch-report. Field order is fixed to keep the output diff-friendly.
 */
#ifndef QW_EVENTS_H
#define QW_EVENTS_H

#include <stddef.h>
#include "qwatch.h"

typedef struct {
    const char *type;        /* "runaway_detected", "action_taken", ... */
    long ts;                 /* seconds since the epoch */
    int has_proc;            /* include pid/name/cpu/rss/peaks */
    pid_t pid;
    const char *name;
    double cpu_pct;          /* negative = omit */
    unsigned long rss_kb;
    double peak_cpu_pct;     /* negative = omit peaks */
    unsigned long peak_rss_kb;
    const char *breach;      /* "cpu" / "mem" / "cpu+mem", or NULL */
    const char *detail;      /* free-form note, or NULL */
} qw_event_rec;

/*
 * Format one event as a single JSON line (without trailing newline)
 * into buf. Returns the line length, or -1 if buf is too small.
 */
int qw_event_format(char *buf, size_t buflen, const qw_event_rec *rec);

/* Format epoch seconds as ISO-8601 UTC: "2026-11-11T20:15:03Z". */
void qw_format_ts(long epoch, char *buf, size_t buflen);

/* Escape a string for inclusion in JSON. Returns -1 if too small. */
int qw_json_escape(char *buf, size_t buflen, const char *s);

#endif /* QW_EVENTS_H */
