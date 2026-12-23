#include "edge_alert.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

/* Appends s as a JSON string (with quotes); returns false if it ran out of room. */
static bool put_str(char **p, char *end, const char *s)
{
    if (!s) {
        s = "";
    }
    if (*p >= end) {
        return false;
    }
    *(*p)++ = '"';
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        char esc[7];
        const char *out = esc;
        size_t n;
        if (c == '"' || c == '\\') {
            esc[0] = '\\';
            esc[1] = (char)c;
            n = 2;
        } else if (c == '\n') {
            out = "\\n";
            n = 2;
        } else if (c < 0x20) {
            snprintf(esc, sizeof(esc), "\\u%04x", c);
            n = 6;
        } else {
            esc[0] = (char)c;
            n = 1;
        }
        if (*p + n >= end) {
            return false;
        }
        memcpy(*p, out, n);
        *p += n;
    }
    if (*p >= end) {
        return false;
    }
    *(*p)++ = '"';
    return true;
}

static bool put_raw(char **p, char *end, const char *fmt_out)
{
    size_t n = strlen(fmt_out);
    if (*p + n >= end) {
        return false;
    }
    memcpy(*p, fmt_out, n);
    *p += n;
    return true;
}

int edge_alert_format(const edge_alert_t *a, char *buf, size_t len)
{
    if (!a || !buf || len < 2) {
        return -1;
    }
    char *p = buf, *end = buf + len - 1;
    char num[64];
    bool ok = true;
    snprintf(num, sizeof(num), "{\"v\":%d,\"node\":", EDGE_ALERT_VERSION);
    ok = ok && put_raw(&p, end, num) && put_str(&p, end, a->node);
    ok = ok && put_raw(&p, end, ",\"kind\":") && put_str(&p, end, a->kind);
    ok = ok && put_raw(&p, end, ",\"label\":") && put_str(&p, end, a->label);
    int sev = a->severity < 0 ? 0 : (a->severity > 3 ? 3 : a->severity);
    snprintf(num, sizeof(num), ",\"sev\":%d,\"seq\":%lu,\"up\":%lu", sev, (unsigned long)a->seq,
             (unsigned long)a->uptime_s);
    ok = ok && put_raw(&p, end, num);
    if (isfinite(a->value)) {
        snprintf(num, sizeof(num), ",\"val\":%.2f", (double)a->value);
        ok = ok && put_raw(&p, end, num);
    }
    if (a->unit) {
        ok = ok && put_raw(&p, end, ",\"unit\":") && put_str(&p, end, a->unit);
    }
    if (a->msg) {
        ok = ok && put_raw(&p, end, ",\"msg\":") && put_str(&p, end, a->msg);
    }
    ok = ok && put_raw(&p, end, "}");
    if (!ok) {
        buf[0] = '\0';
        return -1;
    }
    *p = '\0';
    return (int)(p - buf);
}
