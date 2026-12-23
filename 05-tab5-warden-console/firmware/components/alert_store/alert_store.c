#include "alert_store.h"
#include <ctype.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------ tiny JSON reader
 * Enough for one flat object of strings, numbers, true/false/null. Nested values
 * are skipped. Never reads past `end`.
 */
typedef struct {
    const char *p, *end;
} rd_t;

static void ws(rd_t *r)
{
    while (r->p < r->end && isspace((unsigned char)*r->p)) {
        r->p++;
    }
}

static bool lit(rd_t *r, char c)
{
    ws(r);
    if (r->p < r->end && *r->p == c) {
        r->p++;
        return true;
    }
    return false;
}

static int hexv(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/* Reads a JSON string into out (truncated to cap-1, always terminated). */
static bool str(rd_t *r, char *out, size_t cap)
{
    size_t n = 0;
    if (!lit(r, '"')) {
        return false;
    }
    while (r->p < r->end) {
        char c = *r->p++;
        if (c == '"') {
            if (out && cap) {
                out[n < cap ? n : cap - 1] = '\0';
            }
            return true;
        }
        if ((unsigned char)c < 0x20) {
            return false;
        }
        if (c == '\\') {
            if (r->p >= r->end) {
                return false;
            }
            char e = *r->p++;
            switch (e) {
            case '"': c = '"'; break;
            case '\\': c = '\\'; break;
            case '/': c = '/'; break;
            case 'b': c = '\b'; break;
            case 'f': c = '\f'; break;
            case 'n': c = '\n'; break;
            case 'r': c = '\r'; break;
            case 't': c = '\t'; break;
            case 'u': {
                if (r->end - r->p < 4) {
                    return false;
                }
                int v = 0;
                for (int i = 0; i < 4; i++) {
                    int h = hexv(r->p[i]);
                    if (h < 0) {
                        return false;
                    }
                    v = v * 16 + h;
                }
                r->p += 4;
                c = (v >= 0x20 && v < 0x7f) ? (char)v : '?';   /* the console font is ASCII */
                break;
            }
            default:
                return false;
            }
        }
        if (out && n + 1 < cap) {
            out[n] = c;
        }
        n++;
    }
    return false;
}

static bool number(rd_t *r, double *v)
{
    ws(r);
    const char *s = r->p;
    if (s < r->end && (*s == '-' || *s == '+')) {
        s++;
    }
    while (s < r->end && (isdigit((unsigned char)*s) || *s == '.' || *s == 'e' || *s == 'E' || *s == '-' || *s == '+')) {
        s++;
    }
    if (s == r->p) {
        return false;
    }
    char buf[40];
    size_t n = (size_t)(s - r->p);
    if (n >= sizeof(buf)) {
        return false;
    }
    memcpy(buf, r->p, n);
    buf[n] = '\0';
    char *endp;
    *v = strtod(buf, &endp);
    if (*endp) {
        return false;
    }
    r->p = s;
    return true;
}

static bool skip_value(rd_t *r, int depth);

static bool skip_container(rd_t *r, char open, char close, int depth)
{
    if (!lit(r, open) || depth > 8) {
        return false;
    }
    if (lit(r, close)) {
        return true;
    }
    do {
        if (open == '{') {
            if (!str(r, NULL, 0) || !lit(r, ':')) {
                return false;
            }
        }
        if (!skip_value(r, depth + 1)) {
            return false;
        }
    } while (lit(r, ','));
    return lit(r, close);
}

static bool skip_value(rd_t *r, int depth)
{
    ws(r);
    if (r->p >= r->end) {
        return false;
    }
    char c = *r->p;
    double d;
    if (c == '"') return str(r, NULL, 0);
    if (c == '{') return skip_container(r, '{', '}', depth);
    if (c == '[') return skip_container(r, '[', ']', depth);
    const char *words[] = { "true", "false", "null" };
    for (int i = 0; i < 3; i++) {
        size_t l = strlen(words[i]);
        if ((size_t)(r->end - r->p) >= l && !strncmp(r->p, words[i], l)) {
            r->p += l;
            return true;
        }
    }
    return number(r, &d);
}

bool as_parse(const char *json, size_t len, as_alert_t *a, int *version)
{
    rd_t r = { json, json + len };
    memset(a, 0, sizeof(*a));
    int ver = -1;
    if (!lit(&r, '{')) {
        return false;
    }
    if (!lit(&r, '}')) {
        do {
            char key[16];
            if (!str(&r, key, sizeof(key)) || !lit(&r, ':')) {
                return false;
            }
            ws(&r);
            double num;
            char *dst = NULL;
            size_t cap = 0;
            if (!strcmp(key, "node")) { dst = a->node; cap = sizeof(a->node); }
            else if (!strcmp(key, "kind")) { dst = a->kind; cap = sizeof(a->kind); }
            else if (!strcmp(key, "label")) { dst = a->label; cap = sizeof(a->label); }
            else if (!strcmp(key, "unit")) { dst = a->unit; cap = sizeof(a->unit); }
            else if (!strcmp(key, "msg")) { dst = a->msg; cap = sizeof(a->msg); }
            if (dst) {
                if (!str(&r, dst, cap)) {
                    return false;
                }
            } else if (!strcmp(key, "v") || !strcmp(key, "sev") || !strcmp(key, "seq") || !strcmp(key, "up") ||
                       !strcmp(key, "val")) {
                if (!number(&r, &num)) {
                    return false;
                }
                if (!strcmp(key, "v")) ver = (int)num;
                else if (!strcmp(key, "sev")) a->severity = num < 0 ? 0 : (num > 3 ? 3 : (int)num);
                else if (!strcmp(key, "seq")) a->seq = num < 0 ? 0 : (uint32_t)num;
                else if (!strcmp(key, "up")) a->node_uptime_s = num < 0 ? 0 : (uint32_t)num;
                else { a->value = (float)num; a->has_value = true; }
            } else if (!skip_value(&r, 0)) {
                return false;
            }
        } while (lit(&r, ','));
        if (!lit(&r, '}')) {
            return false;
        }
    }
    ws(&r);
    if (r.p != r.end && *r.p != '\0') {
        return false;   /* trailing garbage */
    }
    if (version) {
        *version = ver;
    }
    return a->node[0] && (a->label[0] || !strcmp(a->kind, "heartbeat"));
}

/* ------------------------------------------------------------ store */

void as_init(as_store_t *s)
{
    memset(s, 0, sizeof(*s));
    s->head = -1;
    s->next_id = 1;
}

size_t as_store_size(void)
{
    return sizeof(as_store_t);
}

static as_node_t *find_node(as_store_t *s, const char *name, bool create)
{
    for (int i = 0; i < s->n_nodes; i++) {
        if (!strcmp(s->nodes[i].name, name)) {
            return &s->nodes[i];
        }
    }
    if (!create) {
        return NULL;
    }
    int idx = s->n_nodes;
    if (idx >= AS_MAX_NODES) {
        /* replace the node heard least recently */
        idx = 0;
        for (int i = 1; i < AS_MAX_NODES; i++) {
            if (s->nodes[i].last_heard_s < s->nodes[idx].last_heard_s) {
                idx = i;
            }
        }
    } else {
        s->n_nodes++;
    }
    memset(&s->nodes[idx], 0, sizeof(as_node_t));
    size_t l = strlen(name);
    l = l < AS_STR - 1 ? l : AS_STR - 1;
    memcpy(s->nodes[idx].name, name, l);
    s->nodes[idx].name[l] = '\0';
    return &s->nodes[idx];
}

static bool seen_before(as_store_t *s, const as_alert_t *a)
{
    for (int i = 0; i < s->count; i++) {
        const as_entry_t *e = as_get(s, i);
        if (e->a.seq == a->seq && !strcmp(e->a.node, a->node) && !strcmp(e->a.label, a->label)) {
            return true;
        }
    }
    return false;
}

as_result_t as_ingest(as_store_t *s, const char *json, size_t len, uint32_t now_s)
{
    as_alert_t a;
    int ver;
    if (!as_parse(json, len, &a, &ver)) {
        s->rejected++;
        return AS_BAD_JSON;
    }
    if (ver != 1) {
        s->rejected++;
        return AS_BAD_VERSION;
    }
    as_node_t *n = find_node(s, a.node, true);
    bool rebooted = a.node_uptime_s < n->node_uptime_s;   /* node restarted: its seq starts again */
    n->last_heard_s = now_s;
    n->node_uptime_s = a.node_uptime_s;
    if (!strcmp(a.kind, "heartbeat")) {
        return AS_HEARTBEAT;
    }
    if (!rebooted && seen_before(s, &a)) {
        s->duplicates++;
        return AS_DUPLICATE;
    }
    n->last_seq = a.seq;
    n->alerts++;
    s->head = (s->head + 1) % AS_MAX_ALERTS;
    as_entry_t *e = &s->entries[s->head];
    e->a = a;
    e->received_s = now_s;
    e->acked = false;
    e->id = s->next_id++;
    if (s->count < AS_MAX_ALERTS) {
        s->count++;
    }
    return AS_ADDED;
}

as_entry_t *as_get(as_store_t *s, int i)
{
    if (i < 0 || i >= s->count) {
        return NULL;
    }
    return &s->entries[(s->head - i + AS_MAX_ALERTS) % AS_MAX_ALERTS];
}

bool as_ack(as_store_t *s, uint32_t id)
{
    for (int i = 0; i < s->count; i++) {
        as_entry_t *e = as_get(s, i);
        if (e->id == id) {
            e->acked = true;
            return true;
        }
    }
    return false;
}

int as_ack_all(as_store_t *s)
{
    int n = 0;
    for (int i = 0; i < s->count; i++) {
        as_entry_t *e = as_get(s, i);
        if (!e->acked) {
            e->acked = true;
            n++;
        }
    }
    return n;
}

int as_unacked(const as_store_t *s, int min_severity)
{
    int n = 0;
    for (int i = 0; i < s->count; i++) {
        const as_entry_t *e = &s->entries[(s->head - i + AS_MAX_ALERTS) % AS_MAX_ALERTS];
        n += (!e->acked && e->a.severity >= min_severity);
    }
    return n;
}

int as_worst_unacked(const as_store_t *s)
{
    int worst = -1;
    for (int i = 0; i < s->count; i++) {
        const as_entry_t *e = &s->entries[(s->head - i + AS_MAX_ALERTS) % AS_MAX_ALERTS];
        if (!e->acked && e->a.severity > worst) {
            worst = e->a.severity;
        }
    }
    return worst;
}

bool as_node_online(const as_node_t *n, uint32_t now_s, uint32_t window_s)
{
    return n->last_heard_s && now_s - n->last_heard_s <= window_s;
}
