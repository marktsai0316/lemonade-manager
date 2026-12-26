#include "net.h"

#include "info.h"
#include "json.h"
#include "keystore.h"

#include <stdio.h>
#include <string.h>

#define TIMEOUT_MS 5000
#define REFRESH_MS 2000
#define RETRY_MS 5000
#define HARDWARE_EVERY 30 /* updates, about once a minute */

static const hardware_t NO_HARDWARE = {"", "", -1, -1, -1};

/* ---------- response ---------- */

static bool parse_model(json_t *j, model_t *model)
{
    char key[24];
    memset(model, 0, sizeof(*model));
    if (!json_take(j, '{')) return false;
    if (json_take(j, '}')) return true;
    do {
        bool ok;
        if (!json_string(j, key, sizeof(key)) || !json_take(j, ':')) return false;
        if (strcmp(key, "model_name") == 0) ok = json_string(j, model->name, sizeof(model->name));
        else if (strcmp(key, "type") == 0) ok = json_string(j, model->type, sizeof(model->type));
        else if (strcmp(key, "device") == 0) ok = json_string(j, model->device, sizeof(model->device));
        else if (strcmp(key, "is_busy") == 0) ok = json_bool(j, &model->busy);
        else ok = json_skip(j);
        if (!ok) return false;
    } while (json_take(j, ','));
    return json_take(j, '}');
}

static bool parse_models(json_t *j, server_info_t *info)
{
    if (!json_take(j, '[')) return false;
    if (json_take(j, ']')) return true;
    do {
        model_t model;
        if (!parse_model(j, &model)) return false;
        if (info->model_count < INFO_MAX_MODELS) info->models[info->model_count] = model;
        info->model_count++;
    } while (json_take(j, ','));
    return json_take(j, ']');
}

bool info_parse(const char *json, size_t length, server_info_t *info)
{
    json_t j = {json, json + length};
    char key[24];
    memset(info, 0, sizeof(*info));
    info->performance = (performance_t){-1, -1, -1, -1, -1, -1, -1, -1, -1};
    if (!json_take(&j, '{')) return false;
    do {
        bool ok;
        if (!json_string(&j, key, sizeof(key)) || !json_take(&j, ':')) return false;
        if (strcmp(key, "version") == 0) ok = json_string(&j, info->version, sizeof(info->version));
        else if (strcmp(key, "all_models_loaded") == 0 && info->model_count == 0) ok = parse_models(&j, info);
        else ok = json_skip(&j);
        if (!ok) return false;
    } while (json_take(&j, ','));
    return json_take(&j, '}') && json_at_end(&j) && info->version[0] != '\0';
}

static bool parse_amount(json_t *j, double *value)
{
    double number;
    if (!json_number(j, &number)) return json_skip(j); /* null when unavailable */
    *value = number >= 0 && number < 1e15 ? number : -1;
    return true;
}

static bool parse_performance(json_t *j, performance_t *p, bool nested)
{
    const struct {
        const char *key;
        double *value;
    } fields[] = {
        {"cpu_percent", &p->cpu_percent}, {"gpu_percent", &p->gpu_percent},
        {"npu_percent", &p->npu_percent}, {"memory_gb", &p->memory_gb},
        {"vram_gb", &p->vram_gb},         {"tokens_per_second", &p->tokens_per_second},
        {"time_to_first_token", &p->first_token_s}, {"request_count_total", &p->requests},
        {"active_requests", &p->active_requests},
    };
    char key[32];
    if (!json_take(j, '{')) return false;
    if (json_take(j, '}')) return true;
    do {
        if (!json_string(j, key, sizeof(key)) || !json_take(j, ':')) return false;
        if (!nested && strcmp(key, "live") == 0) {
            if (!parse_performance(j, p, true)) return false;
            continue;
        }
        double *value = NULL;
        for (size_t i = 0; i < sizeof(fields) / sizeof(fields[0]); i++)
            if (strcmp(key, fields[i].key) == 0) value = fields[i].value;
        if (!(value ? parse_amount(j, value) : json_skip(j))) return false;
    } while (json_take(j, ','));
    return json_take(j, '}');
}

bool info_parse_performance(const char *json, size_t length, performance_t *performance)
{
    json_t j = {json, json + length};
    performance_t parsed = *performance;
    if (!parse_performance(&j, &parsed, false) || !json_at_end(&j)) return false;
    *performance = parsed;
    return true;
}

static bool parse_storage(json_t *j, hardware_t *hardware)
{
    char key[16];
    double bytes;
    if (!json_take(j, '{')) return json_skip(j);
    if (json_take(j, '}')) return true;
    do {
        if (!json_string(j, key, sizeof(key)) || !json_take(j, ':')) return false;
        bytes = -1;
        if (!parse_amount(j, &bytes)) return false;
        if (bytes < 0) continue;
        if (strcmp(key, "free_bytes") == 0) hardware->disk_free_gb = bytes / (1 << 30);
        if (strcmp(key, "total_bytes") == 0) hardware->disk_total_gb = bytes / (1 << 30);
    } while (json_take(j, ','));
    return json_take(j, '}');
}

bool info_parse_hardware(const char *json, size_t length, hardware_t *hardware)
{
    json_t j = {json, json + length};
    hardware_t parsed = NO_HARDWARE;
    char key[24], memory[24] = "";
    if (!json_take(&j, '{')) return false;
    do {
        bool ok;
        if (!json_string(&j, key, sizeof(key)) || !json_take(&j, ':')) return false;
        if (strcmp(key, "OS Version") == 0) ok = json_string(&j, parsed.os, sizeof(parsed.os));
        else if (strcmp(key, "Processor") == 0) ok = json_string(&j, parsed.processor, sizeof(parsed.processor));
        else if (strcmp(key, "Physical Memory") == 0) ok = json_string(&j, memory, sizeof(memory)); /* "32.00 GB" */
        else if (strcmp(key, "model_storage") == 0) ok = parse_storage(&j, &parsed);
        else ok = json_skip(&j);
        if (!ok) return false;
    } while (json_take(&j, ','));
    if (!json_take(&j, '}') || !json_at_end(&j)) return false;
    double total;
    if (sscanf(memory, "%lf GB", &total) == 1 && total > 0 && total < 1e9) parsed.memory_total_gb = total;
    *hardware = parsed;
    return true;
}

/* Returns the HTTP status, or 0 if this is not a complete response. */
static int parse_response(const info_client_t *client, const char **body, size_t *length)
{
    int status = 0;
    const char *end = strstr(client->response, "\r\n\r\n");
    if (end == NULL || sscanf(client->response, "HTTP/1.%*1d %3d", &status) != 1) return 0;
    *body = end + 4;
    *length = client->received - (size_t)(*body - client->response);
    return status;
}

/* ---------- request ---------- */

static const char *const paths[] = {"/v1/health", "/v1/system-stats", "/v1/stats", "/v1/system-info"};
enum { STEP_HEALTH, STEP_USAGE, STEP_STATS, STEP_HARDWARE, STEP_COUNT };

static void start(info_client_t *client, uint64_t now);

static void restart(info_client_t *client)
{
    client->state = INFO_LOADING;
    client->step = 0;
    client->next_ms = 0;
    client->updates = 0;
    client->hardware = NO_HARDWARE;
}

static void end_request(info_client_t *client)
{
    if (client->socket != NO_SOCKET) close_socket(SOCK(client->socket));
    client->socket = NO_SOCKET;
    keystore_wipe(client->request, sizeof(client->request));
}

static void set_state(info_client_t *client, info_state_t state, uint64_t now)
{
    client->state = state;
    client->step = 0;
    client->next_ms = now + (state == INFO_READY ? REFRESH_MS : RETRY_MS);
    if (state == INFO_WRONG_KEY) keystore_wipe(client->key, sizeof(client->key));
}

/* Handles the response, or a failed request if there is none, and starts the next one. */
static void finish(info_client_t *client, bool received, uint64_t now)
{
    const char *body = NULL;
    size_t length = 0;
    int status = received ? parse_response(client, &body, &length) : 0;
    end_request(client);

    if (client->step == STEP_HEALTH) {
        if (status == 401) {
            set_state(client, client->key[0] ? INFO_WRONG_KEY : INFO_NEEDS_KEY, now);
            return;
        }
        if (status != 200 || !info_parse(body, length, &client->next)) {
            set_state(client, INFO_FAILED, now);
            return;
        }
    } else if (status == 200) { /* these are optional */
        if (client->step == STEP_HARDWARE) info_parse_hardware(body, length, &client->hardware);
        else info_parse_performance(body, length, &client->next.performance);
    }
    int steps = client->updates % HARDWARE_EVERY == 0 ? STEP_COUNT : STEP_HARDWARE;
    if (++client->step < steps) {
        start(client, now);
        return;
    }
    client->info = client->next;
    client->updates++;
    set_state(client, INFO_READY, now);
}

static void start(info_client_t *client, uint64_t now)
{
    /* HTTP/1.0: the server sends the body in one piece and then closes the connection */
    int size = snprintf(client->request, sizeof(client->request),
                        "GET %s HTTP/1.0\r\nHost: %s:%u\r\n%s%s%s\r\n", paths[client->step], client->ip,
                        (unsigned)client->port, client->key[0] ? "Authorization: Bearer " : "",
                        client->key, client->key[0] ? "\r\n" : "");
    client->request_size = (size_t)size;
    client->sent = 0;
    client->received = 0;
    client->started_ms = now;
    connect_t result = net_connect(&client->socket, client->ip, client->port);
    client->connected = result == CONNECT_DONE;
    if (result == CONNECT_FAILED) finish(client, false, now);
}

void info_init(info_client_t *client)
{
    memset(client, 0, sizeof(*client));
    client->socket = NO_SOCKET;
}

bool info_select(info_client_t *client, const char *ip, uint16_t port, const char *name)
{
    if (client->port == port && (port == 0 || (strcmp(client->ip, ip) == 0 && strcmp(client->name, name) == 0))) return false;
    end_request(client);
    keystore_wipe(client->key, sizeof(client->key));
    snprintf(client->ip, sizeof(client->ip), "%s", port ? ip : "");
    snprintf(client->name, sizeof(client->name), "%s", port ? name : "");
    client->port = port;
    restart(client);
    return true;
}

bool info_set_key(info_client_t *client, const char *key)
{
    size_t length = strlen(key);
    if (client->port == 0 || length == 0 || length >= sizeof(client->key)) return false;
    /* also keeps line breaks out of the HTTP header */
    for (size_t i = 0; i < length; i++)
        if (key[i] < 0x21 || key[i] > 0x7E) return false;
    end_request(client);
    memcpy(client->key, key, length + 1);
    restart(client);
    return true;
}

void info_clear_key(info_client_t *client)
{
    end_request(client);
    keystore_wipe(client->key, sizeof(client->key));
    restart(client);
}

void info_poll(info_client_t *client, uint64_t now)
{
    if (client->port == 0) return;
    if (client->socket == NO_SOCKET) {
        bool waiting_for_key = client->state == INFO_NEEDS_KEY || client->state == INFO_WRONG_KEY;
        if (!waiting_for_key && now >= client->next_ms) start(client, now);
        return;
    }
    if (now - client->started_ms >= TIMEOUT_MS) {
        finish(client, false, now);
        return;
    }
    if (!client->connected) {
        connect_t result = net_check_connect(client->socket);
        if (result == CONNECT_FAILED) finish(client, false, now);
        if (result != CONNECT_DONE) return;
        client->connected = true;
    }
    while (client->sent < client->request_size) {
        int n = (int)send(SOCK(client->socket), client->request + client->sent,
                          (int)(client->request_size - client->sent), SEND_FLAGS);
        if (n < 0 && WOULD_BLOCK(socket_error())) return;
        if (n <= 0) {
            finish(client, false, now);
            return;
        }
        client->sent += (size_t)n;
    }
    for (;;) {
        size_t space = sizeof(client->response) - 1 - client->received;
        int n = space ? (int)recv(SOCK(client->socket), client->response + client->received, (int)space, 0) : -1;
        if (n < 0 && space && WOULD_BLOCK(socket_error())) return;
        if (n < 0) { /* connection lost, or the response is too large */
            finish(client, false, now);
            return;
        }
        client->received += (size_t)n;
        client->response[client->received] = '\0';
        if (n == 0) {
            finish(client, true, now);
            return;
        }
    }
}
