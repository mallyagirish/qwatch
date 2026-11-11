/*
 * events.c - see events.h.
 */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "events.h"

void qw_format_ts(long epoch, char *buf, size_t buflen)
{
    time_t t = (time_t)epoch;
    struct tm tmv;
    gmtime_r(&t, &tmv);
    strftime(buf, buflen, "%Y-%m-%dT%H:%M:%SZ", &tmv);
}

int qw_json_escape(char *buf, size_t buflen, const char *s)
{
    size_t n = 0;
    const unsigned char *p = (const unsigned char *)s;

    for (; *p; p++) {
        char tmp[8];
        const char *rep = NULL;
        size_t rlen;
        switch (*p) {
        case '"':  rep = "\\\""; break;
        case '\\': rep = "\\\\"; break;
        case '\n': rep = "\\n"; break;
        case '\r': rep = "\\r"; break;
        case '\t': rep = "\\t"; break;
        default:
            if (*p < 0x20) {
                snprintf(tmp, sizeof tmp, "\\u%04x", *p);
                rep = tmp;
            }
            break;
        }
        if (rep) {
            rlen = strlen(rep);
            if (n + rlen + 1 > buflen)
                return -1;
            memcpy(buf + n, rep, rlen);
            n += rlen;
        } else {
            if (n + 2 > buflen)
                return -1;
            buf[n++] = (char)*p;
        }
    }
    if (n + 1 > buflen)
        return -1;
    buf[n] = '\0';
    return (int)n;
}

/* Tiny append-only string builder that reports overflow as -1. */
typedef struct {
    char *buf;
    size_t len;
    size_t cap;
    int ok;
} qw_sb;

static void sb_puts(qw_sb *sb, const char *s)
{
    size_t n = strlen(s);
    if (!sb->ok)
        return;
    if (sb->len + n + 1 > sb->cap) {
        sb->ok = 0;
        return;
    }
    memcpy(sb->buf + sb->len, s, n);
    sb->len += n;
    sb->buf[sb->len] = '\0';
}

static void sb_printf(qw_sb *sb, const char *fmt, ...)
{
    char tmp[128];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(tmp, sizeof tmp, fmt, ap);
    va_end(ap);
    sb_puts(sb, tmp);
}

int qw_event_format(char *buf, size_t buflen, const qw_event_rec *rec)
{
    qw_sb sb;
    char ts[32];
    char esc[QW_NAME_MAX * 6];

    sb.buf = buf;
    sb.len = 0;
    sb.cap = buflen;
    sb.ok = 1;
    if (buflen)
        buf[0] = '\0';

    qw_format_ts(rec->ts, ts, sizeof ts);
    sb_printf(&sb, "{\"ts\":\"%s\",\"event\":\"%s\"", ts, rec->type);

    if (rec->has_proc) {
        if (qw_json_escape(esc, sizeof esc, rec->name ? rec->name : "") < 0)
            return -1;
        sb_printf(&sb, ",\"pid\":%ld,\"name\":\"%s\"",
                  (long)rec->pid, esc);
        if (rec->cpu_pct >= 0.0)
            sb_printf(&sb, ",\"cpu_pct\":%.1f", rec->cpu_pct);
        sb_printf(&sb, ",\"rss_kb\":%lu", rec->rss_kb);
        if (rec->peak_cpu_pct >= 0.0) {
            sb_printf(&sb, ",\"peak_cpu_pct\":%.1f", rec->peak_cpu_pct);
            sb_printf(&sb, ",\"peak_rss_kb\":%lu", rec->peak_rss_kb);
        }
        if (rec->breach && *rec->breach)
            sb_printf(&sb, ",\"breach\":\"%s\"", rec->breach);
    }
    if (rec->detail && *rec->detail) {
        if (qw_json_escape(esc, sizeof esc, rec->detail) < 0)
            return -1;
        sb_printf(&sb, ",\"detail\":\"%s\"", esc);
    }
    sb_puts(&sb, "}");
    if (!sb.ok)
        return -1;
    return (int)sb.len;
}
