/* Reads the version, loaded models and performance of one server
 * (GET /v1/health, /v1/system-stats and /v1/stats), and its hardware (GET /v1/system-info).
 *
 * Never blocks: call info_poll() regularly. Needs an open scanner (it starts Winsock). */
#ifndef INFO_H
#define INFO_H

#include "scanner.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define INFO_MAX_MODELS 8
#define INFO_KEY_SIZE 257

typedef enum {
    INFO_LOADING,
    INFO_READY,
    INFO_NEEDS_KEY,
    INFO_WRONG_KEY,
    INFO_FAILED
} info_state_t;

typedef struct {
    char name[96];
    char type[24];   /* "llm", "image", ... */
    char device[16]; /* "gpu", "cpu", ... */
    bool busy;
} model_t;

/* Negative = not reported by the server */
typedef struct {
    double cpu_percent, gpu_percent, npu_percent;
    double memory_gb, vram_gb; /* in use */
    double tokens_per_second, first_token_s; /* last request */
    double requests, active_requests;
} performance_t;

typedef struct {
    char os[64], processor[96];
    double memory_total_gb, disk_free_gb, disk_total_gb; /* negative = not reported */
} hardware_t;

typedef struct {
    char version[48];
    model_t models[INFO_MAX_MODELS];
    size_t model_count; /* can be more than INFO_MAX_MODELS */
    performance_t performance;
} server_info_t;

typedef struct {
    info_state_t state;
    server_info_t info; /* valid when updates > 0 */
    hardware_t hardware;
    uint32_t updates; /* successful reads since the server was selected */

    /* internal */
    char ip[16];
    char name[SCANNER_HOSTNAME_SIZE];
    uint16_t port; /* 0 = no server */
    char key[INFO_KEY_SIZE];
    int step; /* which of the requests is running */
    server_info_t next; /* filled by the requests, then copied to info */
    intptr_t socket;
    bool connected;
    uint64_t started_ms, next_ms;
    char request[512];
    size_t request_size, sent;
    char response[262144];
    size_t received;
} info_client_t;

void info_init(info_client_t *client);
/* Selects a server; port 0 selects none. Selecting a different one, or one that changed its
 * name, forgets the API key. Returns true if it is a different one. */
bool info_select(info_client_t *client, const char *ip, uint16_t port, const char *name);
/* The key is kept in memory only and sent only to the selected server.
 * Returns false if it is empty, too long or not printable ASCII. */
bool info_set_key(info_client_t *client, const char *key);
void info_clear_key(info_client_t *client);
void info_poll(info_client_t *client, uint64_t now_ms);

bool info_parse(const char *json, size_t length, server_info_t *info);
/* Accepts both performance responses; changes only the values that are present. */
bool info_parse_performance(const char *json, size_t length, performance_t *performance);
bool info_parse_hardware(const char *json, size_t length, hardware_t *hardware);

#endif
