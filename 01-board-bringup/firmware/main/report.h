/*
 * Self-test result table and its text format. Plain C, so the formatter can be
 * compiled on a PC and checked against host/parse_report.py.
 *
 * Every result is printed as one machine-readable line:
 *   SELFTEST,<name>,<PASS|FAIL|SKIP|INFO>,<value>,<detail>
 * followed by a summary line:
 *   SELFTEST_SUMMARY,pass=<n>,fail=<n>,skip=<n>,info=<n>
 */
#pragma once

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    RESULT_PASS = 0,
    RESULT_FAIL,
    RESULT_SKIP,
    RESULT_INFO,
} result_status_t;

#define REPORT_MAX_ITEMS   24
#define REPORT_NAME_LEN    16
#define REPORT_VALUE_LEN   24
#define REPORT_DETAIL_LEN  64

typedef struct {
    char name[REPORT_NAME_LEN];
    result_status_t status;
    char value[REPORT_VALUE_LEN];
    char detail[REPORT_DETAIL_LEN];
} report_item_t;

typedef struct {
    report_item_t items[REPORT_MAX_ITEMS];
    int count;
} report_t;

void report_init(report_t *r);
/* Adds a result. printf-style detail. Commas and newlines are replaced so the line stays parseable. */
void report_add(report_t *r, const char *name, result_status_t status, const char *value, const char *detail_fmt, ...)
__attribute__((format(printf, 5, 6)));
int report_count(const report_t *r, result_status_t status);
const char *report_status_str(result_status_t status);
/* Writes one line for item i into buf; returns the number of characters written. */
int report_format_line(const report_t *r, int i, char *buf, size_t len);
int report_format_summary(const report_t *r, char *buf, size_t len);

#ifdef __cplusplus
}
#endif
