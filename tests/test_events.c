/* test_events.c - JSON-lines formatting and escaping. */
#include <string.h>

#include "test.h"
#include "events.h"

void test_events(void)
{
    char buf[1024];
    char ts[32];
    qw_event_rec rec;

    qw_format_ts(0, ts, sizeof ts);
    CHECK_STR(ts, "1970-01-01T00:00:00Z");
    qw_format_ts(1762812903L, ts, sizeof ts);
    CHECK_STR(ts, "2025-11-10T22:15:03Z");

    memset(&rec, 0, sizeof rec);
    rec.type = "runaway_detected";
    rec.ts = 1762812903L;
    rec.has_proc = 1;
    rec.pid = 42;
    rec.name = "hog";
    rec.cpu_pct = 99.5;
    rec.rss_kb = 250000;
    rec.peak_cpu_pct = 101.25;
    rec.peak_rss_kb = 260000;
    rec.breach = "cpu+mem";
    CHECK(qw_event_format(buf, sizeof buf, &rec) > 0);
    CHECK(strstr(buf, "\"event\":\"runaway_detected\"") != NULL);
    CHECK(strstr(buf, "\"ts\":\"2025-11-10T22:15:03Z\"") != NULL);
    CHECK(strstr(buf, "\"pid\":42") != NULL);
    CHECK(strstr(buf, "\"name\":\"hog\"") != NULL);
    CHECK(strstr(buf, "\"cpu_pct\":99.5") != NULL);
    CHECK(strstr(buf, "\"rss_kb\":250000") != NULL);
    CHECK(strstr(buf, "\"peak_cpu_pct\":101.2") != NULL ||
          strstr(buf, "\"peak_cpu_pct\":101.3") != NULL);
    CHECK(strstr(buf, "\"breach\":\"cpu+mem\"") != NULL);
    CHECK(strstr(buf, "\"detail\"") == NULL);

    /* names with quotes and backslashes get escaped */
    rec.name = "we\"ird\\proc";
    rec.breach = NULL;
    rec.detail = "said \"hi\"";
    CHECK(qw_event_format(buf, sizeof buf, &rec) > 0);
    CHECK(strstr(buf, "\"name\":\"we\\\"ird\\\\proc\"") != NULL);
    CHECK(strstr(buf, "\"detail\":\"said \\\"hi\\\"\"") != NULL);

    /* a too-small buffer is an error, not a truncation */
    {
        char tiny[16];
        CHECK(qw_event_format(tiny, sizeof tiny, &rec) == -1);
    }
}
