/* Talks to a small HTTP server inside this test, on a free port of 127.0.0.1. */
#include "net.h"

#include "info.h"
#include "scanner.h"

#include <stdio.h>
#include <string.h>

static int failures;
#define CHECK(x) \
    do { \
        if (!(x)) { \
            printf("FAILED line %d: %s\n", __LINE__, #x); \
            failures++; \
        } \
    } while (0)

static const char health[] =
    "{\"all_models_loaded\":[{\"device\":\"gpu\",\"is_busy\":true,\"launch_command\":[\"a\",\"--x\"],"
    "\"model_name\":\"Qwen3-4B\",\"parallel\":{\"requests\":1},\"type\":\"llm\"},{\"model_name\":\"Whisper\"}],"
    "\"max_models\":{\"llm\":1},\"model_loaded\":null,\"status\":\"ok\",\"version\":\"2026.52.0\"}";

static const char system_stats[] =
    "{\"cpu_percent\":29.5,\"gpu_percent\":71.0,\"gpus\":[{\"gpu_percent\":5.0}],\"memory_gb\":28,"
    "\"npu_percent\":null,\"vram_gb\":2.15e1}";
static const char stats[] =
    "{\"live\":{\"active_requests\":2,\"estimated_tokens_per_second\":1.0},\"request_count_total\":57,"
    "\"time_to_first_token\":null,\"tokens_per_second\":-1}";

static const char system_info[] =
    "{\"OS Version\":\"Windows 10\",\"Physical Memory\":\"32.00 GB\",\"Processor\":\"i7\","
    "\"model_storage\":{\"free_bytes\":1073741824,\"path\":\"C:\\\\x\",\"total_bytes\":4294967296},\"recipes\":{}}";

static void test_hardware(void)
{
    hardware_t h;
    CHECK(info_parse_hardware(system_info, strlen(system_info), &h));
    CHECK(strcmp(h.os, "Windows 10") == 0 && strcmp(h.processor, "i7") == 0);
    CHECK(h.memory_total_gb == 32 && h.disk_free_gb == 1 && h.disk_total_gb == 4);
    for (size_t n = 0; n < strlen(system_info); n++) CHECK(!info_parse_hardware(system_info, n, &h));
    CHECK(info_parse_hardware("{\"model_storage\":null}", 22, &h) && h.disk_free_gb < 0 && h.memory_total_gb < 0);
}

static void test_performance(void)
{
    server_info_t info;
    performance_t *p = &info.performance;
    CHECK(info_parse(health, strlen(health), &info));
    CHECK(p->cpu_percent < 0 && p->requests < 0 && p->active_requests < 0);
    for (size_t n = 0; n < strlen(system_stats); n++) CHECK(!info_parse_performance(system_stats, n, p));
    CHECK(p->cpu_percent < 0); /* a broken response changes nothing */
    CHECK(info_parse_performance(system_stats, strlen(system_stats), p));
    CHECK(info_parse_performance(stats, strlen(stats), p));
    CHECK(p->cpu_percent == 29.5 && p->gpu_percent == 71 && p->memory_gb == 28 && p->vram_gb == 21.5);
    CHECK(p->npu_percent < 0 && p->first_token_s < 0 && p->tokens_per_second < 0);
    CHECK(p->requests == 57 && p->active_requests == 2);
    CHECK(info_parse_performance("{\"cpu_percent\":1e999}", 21, p) && p->cpu_percent < 0);
    info_parse_performance("{\"cpu_percent\":1-2}", 19, p); /* not a number: ignored */
    CHECK(p->cpu_percent < 0);
}

static void test_parser(void)
{
    server_info_t info;
    CHECK(info_parse(health, strlen(health), &info));
    CHECK(strcmp(info.version, "2026.52.0") == 0 && info.model_count == 2);
    CHECK(strcmp(info.models[0].name, "Qwen3-4B") == 0 && info.models[0].busy);
    CHECK(strcmp(info.models[0].type, "llm") == 0 && strcmp(info.models[0].device, "gpu") == 0);
    CHECK(strcmp(info.models[1].name, "Whisper") == 0 && !info.models[1].busy);
    for (size_t n = 0; n < strlen(health); n++) CHECK(!info_parse(health, n, &info));

    const char *none = "{\"version\":\"1\",\"all_models_loaded\":[]}";
    CHECK(info_parse(none, strlen(none), &info) && info.model_count == 0);
    CHECK(!info_parse("{\"status\":\"ok\"}", 15, &info));

    char many[2048] = "{\"version\":\"1\",\"all_models_loaded\":[{}";
    for (int i = 0; i < 19; i++) strcat(many, ",{\"model_name\":\"m\"}");
    strcat(many, "]}");
    CHECK(info_parse(many, strlen(many), &info) && info.model_count == 20);
}

static info_client_t client;
static intptr_t listener;
static char request[1024];
static uint64_t now = 1000;

static void poll_for(int ms)
{
    for (int i = 0; i < ms / 5; i++) {
        info_poll(&client, now);
        scanner_sleep_ms(5);
    }
}

/* Answers one request, in two parts. */
static void answer(const char *head, const char *body)
{
    char text[2048];
    int size = snprintf(text, sizeof(text), "%s\r\nContent-Type: application/json\r\n\r\n%s", head, body);
    poll_for(100);
    intptr_t s = (intptr_t)accept(SOCK(listener), NULL, NULL);
    CHECK(s != NO_SOCKET);
    if (s == NO_SOCKET) return;
    poll_for(50);
    int n = (int)recv(SOCK(s), request, sizeof(request) - 1, 0);
    request[n > 0 ? n : 0] = '\0';
    send(SOCK(s), text, size / 2, 0);
    poll_for(30);
    send(SOCK(s), text + size / 2, size - size / 2, 0);
    close_socket(SOCK(s));
    poll_for(100);
}

static bool request_waiting(void)
{
    poll_for(100);
    intptr_t s = (intptr_t)accept(SOCK(listener), NULL, NULL);
    if (s == NO_SOCKET) return false;
    close_socket(SOCK(s));
    return true;
}

static void test_client(void)
{
    static scanner_t scanner;
    struct sockaddr_in a;
    socklen_t size = sizeof(a);
    CHECK(scanner_open(&scanner, 0));
    listener = (intptr_t)socket(AF_INET, SOCK_STREAM, 0);
    memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    CHECK(bind(SOCK(listener), (struct sockaddr *)&a, sizeof(a)) == 0 && listen(SOCK(listener), 5) == 0);
    getsockname(SOCK(listener), (struct sockaddr *)&a, &size);
    net_set_nonblocking(listener); /* a missing request fails a check instead of hanging */
    uint16_t port = ntohs(a.sin_port);

    info_init(&client);
    CHECK(!info_set_key(&client, "key")); /* no server selected */
    info_select(&client, "127.0.0.1", port, "pc");
    answer("HTTP/1.1 401 Unauthorized", "{}");
    CHECK(client.state == INFO_NEEDS_KEY);
    CHECK(strncmp(request, "GET /v1/health HTTP/1.0\r\n", 25) == 0);
    CHECK(strstr(request, "Authorization") == NULL);
    now += 60000;
    CHECK(!request_waiting()); /* does not retry without a key */

    CHECK(!info_set_key(&client, ""));
    CHECK(!info_set_key(&client, "a\r\nX-Evil: 1"));
    CHECK(info_set_key(&client, "wrong"));
    answer("HTTP/1.1 401 Unauthorized", "{}");
    CHECK(client.state == INFO_WRONG_KEY && client.key[0] == '\0');

    CHECK(info_set_key(&client, "secret"));
    answer("HTTP/1.1 200 OK", health);
    CHECK(client.state == INFO_LOADING);
    answer("HTTP/1.1 200 OK", system_stats);
    CHECK(strncmp(request, "GET /v1/system-stats ", 21) == 0);
    answer("HTTP/1.1 404 Not Found", "{}"); /* performance is optional */
    CHECK(strncmp(request, "GET /v1/stats ", 14) == 0);
    answer("HTTP/1.1 200 OK", system_info);
    CHECK(strncmp(request, "GET /v1/system-info ", 20) == 0);
    CHECK(client.updates == 1 && client.hardware.memory_total_gb == 32);
    CHECK(client.state == INFO_READY && client.info.model_count == 2);
    CHECK(client.info.performance.cpu_percent == 29.5 && client.info.performance.requests < 0);
    CHECK(strstr(request, "\r\nAuthorization: Bearer secret\r\n\r\n") != NULL);
    CHECK(client.request[0] == '\0');

    now += 60000; /* refreshes by itself with the same key */
    answer("HTTP/1.1 500 Error", "{}");
    CHECK(client.state == INFO_FAILED && strstr(request, "Bearer secret") != NULL);

    /* neither does the same address under another name */
    info_select(&client, "127.0.0.1", port, "pc");
    CHECK(client.key[0] != '\0');
    info_select(&client, "127.0.0.1", port, "other");
    CHECK(client.key[0] == '\0');
    info_select(&client, "127.0.0.1", port, "pc");
    CHECK(info_set_key(&client, "secret"));
    info_clear_key(&client);
    CHECK(client.key[0] == '\0' && client.request[0] == '\0' && client.state == INFO_LOADING);
    CHECK(info_set_key(&client, "secret"));

    /* another server never receives the key */
    info_select(&client, "127.0.0.2", port, "pc");
    CHECK(client.key[0] == '\0');
    info_select(&client, "127.0.0.1", port, "pc");
    answer("HTTP/1.1 200 OK", "not json");
    CHECK(client.state == INFO_FAILED && strstr(request, "Authorization") == NULL);

    /* a server that never answers */
    now += 60000;
    poll_for(50);
    now += 5000;
    info_poll(&client, now);
    CHECK(client.state == INFO_FAILED && client.socket == NO_SOCKET);

    info_select(&client, "", 0, "pc");
    close_socket(SOCK(listener));
    scanner_close(&scanner);
}

int main(void)
{
    test_parser();
    test_performance();
    test_hardware();
    test_client();
    printf(failures ? "%d check(s) failed\n" : "All tests passed\n", failures);
    return failures != 0;
}
