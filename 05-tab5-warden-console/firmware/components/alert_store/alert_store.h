/*
 * Alert store for the warden console: parses edge-alert JSON (see common/edge_alert),
 * drops UDP duplicates, keeps the newest alerts and tracks every node that has been heard.
 * Plain C99 with no dependencies, so it is unit-tested on a PC.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define AS_MAX_ALERTS   40
#define AS_MAX_NODES    16
#define AS_STR          32
#define AS_MSG          64

typedef struct {
    char node[AS_STR];
    char kind[AS_STR];
    char label[AS_STR];
    char unit[AS_STR];
    char msg[AS_MSG];
    int severity;          /* 0..3 */
    uint32_t seq;
    uint32_t node_uptime_s;
    float value;
    bool has_value;
} as_alert_t;

typedef struct {
    as_alert_t a;
    uint32_t received_s;   /* console time when it arrived */
    bool acked;
    uint32_t id;           /* console-wide id, increases */
} as_entry_t;

typedef struct {
    char name[AS_STR];
    uint32_t last_heard_s;
    uint32_t last_seq;
    uint32_t alerts;
    uint32_t node_uptime_s;
} as_node_t;

typedef struct {
    as_entry_t entries[AS_MAX_ALERTS];   /* ring buffer */
    int count, head;                     /* head = index of the newest */
    as_node_t nodes[AS_MAX_NODES];
    int n_nodes;
    uint32_t next_id;
    uint32_t duplicates, rejected;
} as_store_t;

typedef enum {
    AS_ADDED = 0,
    AS_DUPLICATE,      /* same node + seq seen before (UDP sends each alert 3 times) */
    AS_HEARTBEAT,      /* kind == "heartbeat": updates the node, not the list */
    AS_BAD_JSON,
    AS_BAD_VERSION,
} as_result_t;

/* Parses one alert. Returns false on malformed JSON or a missing node/label. */
bool as_parse(const char *json, size_t len, as_alert_t *out, int *version);

void as_init(as_store_t *s);
/* Parses and stores a received datagram. now_s is the console's clock. */
as_result_t as_ingest(as_store_t *s, const char *json, size_t len, uint32_t now_s);
/* i = 0 is the newest. Returns NULL past the end. */
as_entry_t *as_get(as_store_t *s, int i);
bool as_ack(as_store_t *s, uint32_t id);
int as_ack_all(as_store_t *s);
int as_unacked(const as_store_t *s, int min_severity);
/* Highest severity among unacknowledged alerts, or -1 if none. */
int as_worst_unacked(const as_store_t *s);
/* Node is online if heard within `window_s`. */
bool as_node_online(const as_node_t *n, uint32_t now_s, uint32_t window_s);
size_t as_store_size(void);

#ifdef __cplusplus
}
#endif
