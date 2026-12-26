/* Text version of the scanner: scan_cli [seconds] */
#include "scanner.h"

#include <stdio.h>
#include <stdlib.h>

int main(int argc, char **argv)
{
    static scanner_t scanner;
    static const char *const states[] = {"checking", "reachable", "unreachable"};
    int seconds = argc > 1 ? atoi(argv[1]) : 6;
    if (seconds < 1 || seconds > 3600) {
        fprintf(stderr, "Usage: %s [seconds, 1-3600]\n", argv[0]);
        return 2;
    }
    if (!scanner_open(&scanner, SCANNER_BEACON_PORT)) {
        fprintf(stderr, "%s\n", scanner.error);
        return 1;
    }

    printf("Listening on UDP %d for %d s...\n", SCANNER_BEACON_PORT, seconds);
    uint64_t end = scanner_now_ms() + (uint64_t)seconds * 1000;
    while (scanner_now_ms() < end) {
        scanner_poll(&scanner, scanner_now_ms());
        scanner_sleep_ms(50);
    }

    for (size_t i = 0; i < scanner.count; i++) {
        const server_t *s = &scanner.servers[i];
        printf("%-24s http://%s:%u  %s%s\n", s->hostname, s->ip, (unsigned)s->port,
               states[s->state], s->is_local ? " (this PC)" : "");
    }
    printf("%u server(s) found\n", (unsigned)scanner.count);
    scanner_close(&scanner);
    return 0;
}
