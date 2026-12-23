#include "report.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static void sanitize(char *s)
{
    for (; *s; s++) {
        if (*s == ',' || *s == '\n' || *s == '\r') {
            *s = (*s == ',') ? ';' : ' ';
        }
    }
}

static void copy_field(char *dst, size_t len, const char *src)
{
    if (!src) {
        src = "";
    }
    snprintf(dst, len, "%s", src);
    sanitize(dst);
}

void report_init(report_t *r)
{
    memset(r, 0, sizeof(*r));
}

void report_add(report_t *r, const char *name, result_status_t status, const char *value, const char *detail_fmt, ...)
{
    if (r->count >= REPORT_MAX_ITEMS) {
        return;
    }
    report_item_t *it = &r->items[r->count++];
    copy_field(it->name, sizeof(it->name), name);
    copy_field(it->value, sizeof(it->value), value);
    it->status = status;
    if (detail_fmt) {
        va_list ap;
        va_start(ap, detail_fmt);
        vsnprintf(it->detail, sizeof(it->detail), detail_fmt, ap);
        va_end(ap);
        sanitize(it->detail);
    } else {
        it->detail[0] = '\0';
    }
}

int report_count(const report_t *r, result_status_t status)
{
    int n = 0;
    for (int i = 0; i < r->count; i++) {
        n += (r->items[i].status == status);
    }
    return n;
}

const char *report_status_str(result_status_t status)
{
    switch (status) {
    case RESULT_PASS: return "PASS";
    case RESULT_FAIL: return "FAIL";
    case RESULT_SKIP: return "SKIP";
    case RESULT_INFO: return "INFO";
    default:          return "????";
    }
}

int report_format_line(const report_t *r, int i, char *buf, size_t len)
{
    if (i < 0 || i >= r->count) {
        return 0;
    }
    const report_item_t *it = &r->items[i];
    return snprintf(buf, len, "SELFTEST,%s,%s,%s,%s", it->name, report_status_str(it->status), it->value, it->detail);
}

int report_format_summary(const report_t *r, char *buf, size_t len)
{
    return snprintf(buf, len, "SELFTEST_SUMMARY,pass=%d,fail=%d,skip=%d,info=%d",
                    report_count(r, RESULT_PASS), report_count(r, RESULT_FAIL),
                    report_count(r, RESULT_SKIP), report_count(r, RESULT_INFO));
}
