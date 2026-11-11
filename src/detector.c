/*
 * detector.c - see detector.h.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "detector.h"

const char *qw_breach_str(int mask, char buf[8])
{
    if (mask == (QW_BREACH_CPU | QW_BREACH_MEM))
        strcpy(buf, "cpu+mem");
    else if (mask == QW_BREACH_CPU)
        strcpy(buf, "cpu");
    else if (mask == QW_BREACH_MEM)
        strcpy(buf, "mem");
    else
        buf[0] = '\0';
    return buf;
}

typedef struct {
    pid_t pid;
    char name[QW_NAME_MAX];
    int runaway;
    int over_count;
    int under_count;
    double peak_cpu_pct;
    unsigned long peak_rss_kb;
    double last_cpu_pct;
    unsigned long last_rss_kb;
    long first_over_ts;
} qw_entry;

struct qw_detector {
    qw_config cfg;
    qw_event_fn cb;
    void *ctx;
    qw_entry *entries;
    int count;
    int cap;
};

qw_detector *qw_detector_new(const qw_config *cfg, qw_event_fn cb,
                             void *ctx)
{
    qw_detector *det = calloc(1, sizeof *det);
    if (!det)
        return NULL;
    det->cfg = *cfg;
    det->cb = cb;
    det->ctx = ctx;
    return det;
}

void qw_detector_free(qw_detector *det)
{
    if (!det)
        return;
    free(det->entries);
    free(det);
}

int qw_detector_tracked(const qw_detector *det)
{
    return det ? det->count : 0;
}

static qw_entry *find_entry(qw_detector *det, pid_t pid)
{
    int i;
    for (i = 0; i < det->count; i++)
        if (det->entries[i].pid == pid)
            return &det->entries[i];
    return NULL;
}

static qw_entry *new_entry(qw_detector *det, const qw_sample *s)
{
    qw_entry *e;
    if (det->count == det->cap) {
        int ncap = det->cap ? det->cap * 2 : 32;
        qw_entry *grown = realloc(det->entries,
                                  (size_t)ncap * sizeof *grown);
        if (!grown)
            return NULL;
        det->entries = grown;
        det->cap = ncap;
    }
    e = &det->entries[det->count++];
    memset(e, 0, sizeof *e);
    e->pid = s->pid;
    snprintf(e->name, QW_NAME_MAX, "%s", s->name);
    return e;
}

static void drop_entry(qw_detector *det, qw_entry *e)
{
    int idx = (int)(e - det->entries);
    det->entries[idx] = det->entries[det->count - 1];
    det->count--;
}

static void emit(qw_detector *det, qw_det_event_type type,
                 const qw_entry *e, long now)
{
    qw_det_event ev;
    if (!det->cb)
        return;
    memset(&ev, 0, sizeof ev);
    ev.type = type;
    ev.pid = e->pid;
    snprintf(ev.name, QW_NAME_MAX, "%s", e->name);
    ev.cpu_pct = e->last_cpu_pct;
    ev.rss_kb = e->last_rss_kb;
    ev.peak_cpu_pct = e->peak_cpu_pct;
    ev.peak_rss_kb = e->peak_rss_kb;
    ev.breach_mask = 0;
    ev.first_over_ts = e->first_over_ts;
    ev.event_ts = now;
    det->cb(&ev, det->ctx);
}

static int breach_of(const qw_config *cfg, const qw_sample *s)
{
    int mask = 0;
    if (s->cpu_pct >= 0.0 && s->cpu_pct >= cfg->cpu_threshold_pct)
        mask |= QW_BREACH_CPU;
    if (cfg->mem_threshold_kb > 0 && s->rss_kb >= cfg->mem_threshold_kb)
        mask |= QW_BREACH_MEM;
    return mask;
}

void qw_detector_update(qw_detector *det, const qw_sample *s, long now)
{
    qw_entry *e = find_entry(det, s->pid);
    int mask;

    if (e && strcmp(e->name, s->name) != 0) {
        /* pid got reused by a different process */
        if (e->runaway)
            emit(det, QW_EV_EXITED, e, now);
        drop_entry(det, e);
        e = NULL;
    }
    if (!e) {
        e = new_entry(det, s);
        if (!e)
            return;
    }

    e->last_cpu_pct = s->cpu_pct;
    e->last_rss_kb = s->rss_kb;
    mask = breach_of(&det->cfg, s);

    if (mask) {
        if (e->over_count == 0) {
            e->first_over_ts = now;
            e->peak_cpu_pct = s->cpu_pct;
            e->peak_rss_kb = s->rss_kb;
        }
        e->over_count++;
        e->under_count = 0;
        if (s->cpu_pct > e->peak_cpu_pct)
            e->peak_cpu_pct = s->cpu_pct;
        if (s->rss_kb > e->peak_rss_kb)
            e->peak_rss_kb = s->rss_kb;
        if (!e->runaway && e->over_count >= det->cfg.sustain_samples) {
            qw_det_event ev;
            e->runaway = 1;
            memset(&ev, 0, sizeof ev);
            ev.type = QW_EV_RUNAWAY;
            ev.pid = e->pid;
            snprintf(ev.name, QW_NAME_MAX, "%s", e->name);
            ev.cpu_pct = s->cpu_pct;
            ev.rss_kb = s->rss_kb;
            ev.peak_cpu_pct = e->peak_cpu_pct;
            ev.peak_rss_kb = e->peak_rss_kb;
            ev.breach_mask = mask;
            ev.first_over_ts = e->first_over_ts;
            ev.event_ts = now;
            if (det->cb)
                det->cb(&ev, det->ctx);
        }
    } else {
        e->over_count = 0;
        if (e->runaway) {
            e->under_count++;
            if (e->under_count >= det->cfg.clear_samples) {
                e->runaway = 0;
                e->under_count = 0;
                emit(det, QW_EV_CLEARED, e, now);
            }
        }
    }
}

void qw_detector_sweep(qw_detector *det, const pid_t *live, int nlive,
                       long now)
{
    int i = 0;
    while (i < det->count) {
        qw_entry *e = &det->entries[i];
        int j, alive = 0;
        for (j = 0; j < nlive; j++)
            if (live[j] == e->pid) {
                alive = 1;
                break;
            }
        if (alive) {
            i++;
            continue;
        }
        if (e->runaway)
            emit(det, QW_EV_EXITED, e, now);
        drop_entry(det, e);  /* entry at i is now a different one */
    }
}
