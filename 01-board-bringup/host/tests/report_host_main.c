/* Host build of report.c: prints a sample report so the Python parser can be tested against the real formatter. */
#include <stdio.h>
#include "report.h"

int main(void)
{
    report_t r;
    report_init(&r);
    report_add(&r, "psram", RESULT_PASS, "32 MiB", "free %u KiB", 32000u);
    report_add(&r, "mic", RESULT_FAIL, "-90.3 dBFS", "range %d..%d, clipped %d", -1, 1, 0);
    report_add(&r, "sd_mount", RESULT_SKIP, "-", "detail, with commas,\nand newline");
    report_add(&r, "lcd", RESULT_INFO, "41.2 fps", "check colour bars R G B W K");
    char line[160];
    for (int i = 0; i < r.count; i++) {
        report_format_line(&r, i, line, sizeof(line));
        printf("I (1234) bringup: noise before\n%s\n", line);
    }
    report_format_summary(&r, line, sizeof(line));
    printf("%s\n", line);
    return 0;
}
