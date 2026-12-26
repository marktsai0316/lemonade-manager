/* Finds Lemonade servers by listening for their UDP beacons.
 *
 * No LVGL, threads or heap: call scanner_poll() regularly from one thread.
 */
#ifndef SCANNER_H
#define SCANNER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SCANNER_BEACON_PORT 13305
#define SCANNER_MAX_SERVERS 64
#define SCANNER_HOSTNAME_SIZE 64
#define SCANNER_EXPIRE_MS 10000 /* servers send a beacon every 2 s */

typedef enum {
    SERVER_CHECKING,
    SERVER_REACHABLE,
    SERVER_UNREACHABLE /* sends beacons but refuses connections, e.g. host=localhost */
} server_state_t;

typedef struct {
    char hostname[SCANNER_HOSTNAME_SIZE];
    char ip[16];
    uint16_t port;
    bool is_local; /* runs on this machine */
    server_state_t state;
    uint64_t first_seen_ms;
    uint64_t last_seen_ms;

    /* internal: reachability check */
    intptr_t probe_socket;
    uint64_t probe_started_ms;
    uint64_t next_probe_ms;
} server_t;

typedef struct {
    server_t servers[SCANNER_MAX_SERVERS];
    size_t count;
    uint32_t revision; /* changes when a server is added, removed or changes state */
    intptr_t socket;
    char error[96];
} scanner_t;

/* Returns false and fills scanner->error on failure. Port 0 picks a free port. */
bool scanner_open(scanner_t *scanner, uint16_t port);
void scanner_poll(scanner_t *scanner, uint64_t now_ms);
void scanner_close(scanner_t *scanner);
uint16_t scanner_port(const scanner_t *scanner);

/* Parses {"service":"lemonade","hostname":"...","url":"http://ip:port/..."}. */
bool scanner_parse_beacon(const char *data, size_t length,
                          char hostname[SCANNER_HOSTNAME_SIZE], uint16_t *port);

uint64_t scanner_now_ms(void);
void scanner_sleep_ms(uint32_t ms);

#endif
