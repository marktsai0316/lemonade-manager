#include "net.h"

#include "json.h"
#include "scanner.h"

#include <stdio.h>
#include <string.h>

#define MAX_PACKETS_PER_POLL 256
#define PROBE_TIMEOUT_MS 2000
#define PROBE_INTERVAL_MS 5000

/* ---------- beacon parsing ---------- */

static bool parse_url_port(const char *url, uint16_t *port)
{
    const char *p;
    if (strncmp(url, "http://", 7) == 0) p = url + 7;
    else if (strncmp(url, "https://", 8) == 0) p = url + 8;
    else return false;

    const char *colon = NULL;
    for (; *p && *p != '/' && *p != '?' && *p != '#'; p++) {
        if (*p == ':') colon = p;
        else if (*p == ']') colon = NULL;
    }
    if (colon == NULL || colon + 1 == p) return false;

    uint32_t value = 0;
    for (const char *d = colon + 1; d < p; d++) {
        if (*d < '0' || *d > '9') return false;
        value = value * 10 + (uint32_t)(*d - '0');
        if (value > 65535) return false;
    }
    if (value == 0) return false;
    *port = (uint16_t)value;
    return true;
}

bool scanner_parse_beacon(const char *data, size_t length,
                          char hostname[SCANNER_HOSTNAME_SIZE], uint16_t *port)
{
    json_t j = {data, data + length};
    char key[16], service[16] = "", url[256] = "";
    hostname[0] = '\0';

    if (!json_take(&j, '{')) return false;
    do {
        bool ok;
        if (!json_string(&j, key, sizeof(key)) || !json_take(&j, ':')) return false;
        if (strcmp(key, "service") == 0) ok = json_string(&j, service, sizeof(service));
        else if (strcmp(key, "hostname") == 0) ok = json_string(&j, hostname, SCANNER_HOSTNAME_SIZE);
        else if (strcmp(key, "url") == 0) ok = json_string(&j, url, sizeof(url));
        else ok = json_skip(&j);
        if (!ok) return false;
    } while (json_take(&j, ','));
    if (!json_take(&j, '}')) return false;
    return json_at_end(&j) && strcmp(service, "lemonade") == 0 && parse_url_port(url, port);
}

/* ---------- sockets ---------- */

/* Only an address that belongs to this machine can be bound. */
static bool is_own_address(struct in_addr address)
{
    struct sockaddr_in local;
    intptr_t s = (intptr_t)socket(AF_INET, SOCK_DGRAM, 0);
    if (s == NO_SOCKET) return false;
    memset(&local, 0, sizeof(local));
    local.sin_family = AF_INET;
    local.sin_addr = address;
    bool own = bind(SOCK(s), (struct sockaddr *)&local, sizeof(local)) == 0;
    close_socket(SOCK(s));
    return own;
}

static void end_probe(server_t *server)
{
    if (server->probe_socket != NO_SOCKET) close_socket(SOCK(server->probe_socket));
    server->probe_socket = NO_SOCKET;
}

static void finish_probe(scanner_t *scanner, server_t *server, bool reachable, uint64_t now)
{
    server_state_t state = reachable ? SERVER_REACHABLE : SERVER_UNREACHABLE;
    end_probe(server);
    server->next_probe_ms = now + PROBE_INTERVAL_MS;
    if (server->state != state) {
        server->state = state;
        scanner->revision++;
    }
}

static void handle_probe(scanner_t *scanner, server_t *server, connect_t result, uint64_t now)
{
    if (result != CONNECT_WAITING) finish_probe(scanner, server, result == CONNECT_DONE, now);
    else if (now - server->probe_started_ms >= PROBE_TIMEOUT_MS) finish_probe(scanner, server, false, now);
}

static void start_probe(scanner_t *scanner, server_t *server, uint64_t now)
{
    server->probe_started_ms = now;
    handle_probe(scanner, server, net_connect(&server->probe_socket, server->ip, server->port), now);
}

static void check_probe(scanner_t *scanner, server_t *server, uint64_t now)
{
    handle_probe(scanner, server, net_check_connect(server->probe_socket), now);
}

/* ---------- server list ---------- */

static void remove_server(scanner_t *scanner, size_t index)
{
    end_probe(&scanner->servers[index]);
    scanner->count--;
    memmove(&scanner->servers[index], &scanner->servers[index + 1],
            (scanner->count - index) * sizeof(server_t));
    scanner->revision++;
}

static void handle_beacon(scanner_t *scanner, struct in_addr sender, const char *data,
                          size_t length, uint64_t now)
{
    char hostname[SCANNER_HOSTNAME_SIZE];
    char ip[16];
    uint16_t port;
    if (!scanner_parse_beacon(data, length, hostname, &port)) return;
    /* A server on this machine sends one beacon per network adapter: list it once, by the
     * address that works even when it only accepts local connections. */
    bool local = is_own_address(sender);
    if (local) sender.s_addr = htonl(INADDR_LOOPBACK);
    /* Trust the packet's sender, not the address written in the beacon. */
    if (inet_ntop(AF_INET, &sender, ip, sizeof(ip)) == NULL) return;

    for (size_t i = 0; i < scanner->count; i++) {
        server_t *server = &scanner->servers[i];
        if (server->port == port && strcmp(server->ip, ip) == 0) {
            server->last_seen_ms = now;
            if (strcmp(server->hostname, hostname) != 0) {
                memcpy(server->hostname, hostname, sizeof(hostname));
                scanner->revision++;
            }
            return;
        }
    }

    if (scanner->count == SCANNER_MAX_SERVERS) return;
    server_t *server = &scanner->servers[scanner->count++];
    memset(server, 0, sizeof(*server));
    memcpy(server->hostname, hostname, sizeof(hostname));
    memcpy(server->ip, ip, sizeof(ip));
    server->port = port;
    server->is_local = local;
    server->first_seen_ms = now;
    server->last_seen_ms = now;
    server->probe_socket = NO_SOCKET;
    server->next_probe_ms = now;
    scanner->revision++;
}

/* ---------- public API ---------- */

static bool fail(scanner_t *scanner, const char *what)
{
    snprintf(scanner->error, sizeof(scanner->error), "%s (error %d)", what, socket_error());
    scanner_close(scanner);
    return false;
}

bool scanner_open(scanner_t *scanner, uint16_t port)
{
    struct sockaddr_in local;
    int on = 1;
    memset(scanner, 0, sizeof(*scanner));
    scanner->socket = NO_SOCKET;
#ifdef _WIN32
    WSADATA data;
    int result = WSAStartup(MAKEWORD(2, 2), &data);
    if (result != 0) {
        snprintf(scanner->error, sizeof(scanner->error), "WSAStartup failed (error %d)", result);
        return false;
    }
#endif
    scanner->socket = (intptr_t)socket(AF_INET, SOCK_DGRAM, 0);
    if (scanner->socket == NO_SOCKET) {
        fail(scanner, "Cannot create UDP socket");
#ifdef _WIN32
        WSACleanup();
#endif
        return false;
    }
    /* Share the port with the Lemonade app and "lemonade scan". */
    setsockopt(SOCK(scanner->socket), SOL_SOCKET, SO_REUSEADDR, (const char *)&on, sizeof(on));

    memset(&local, 0, sizeof(local));
    local.sin_family = AF_INET;
    local.sin_addr.s_addr = htonl(INADDR_ANY);
    local.sin_port = htons(port);
    if (bind(SOCK(scanner->socket), (struct sockaddr *)&local, sizeof(local)) != 0)
        return fail(scanner, "Cannot listen on the UDP port");
    if (!net_set_nonblocking(scanner->socket))
        return fail(scanner, "Cannot configure the UDP socket");
    return true;
}

void scanner_poll(scanner_t *scanner, uint64_t now)
{
    if (scanner->socket == NO_SOCKET) return;

    for (int i = 0; i < MAX_PACKETS_PER_POLL; i++) {
        char packet[2048];
        struct sockaddr_in from;
        socklen_t from_size = sizeof(from);
        int n = (int)recvfrom(SOCK(scanner->socket), packet, sizeof(packet), 0,
                              (struct sockaddr *)&from, &from_size);
        if (n >= 0) handle_beacon(scanner, from.sin_addr, packet, (size_t)n, now);
        else if (WOULD_BLOCK(socket_error())) break;
    }

    for (size_t i = scanner->count; i-- > 0;) {
        server_t *server = &scanner->servers[i];
        if (now - server->last_seen_ms >= SCANNER_EXPIRE_MS) remove_server(scanner, i);
        else if (server->probe_socket != NO_SOCKET) check_probe(scanner, server, now);
        else if (now >= server->next_probe_ms) start_probe(scanner, server, now);
    }
}

void scanner_close(scanner_t *scanner)
{
    if (scanner->socket == NO_SOCKET) return;
    while (scanner->count > 0) remove_server(scanner, scanner->count - 1);
    close_socket(SOCK(scanner->socket));
    scanner->socket = NO_SOCKET;
#ifdef _WIN32
    WSACleanup();
#endif
}

uint16_t scanner_port(const scanner_t *scanner)
{
    struct sockaddr_in local;
    socklen_t size = sizeof(local);
    if (scanner->socket == NO_SOCKET ||
        getsockname(SOCK(scanner->socket), (struct sockaddr *)&local, &size) != 0) return 0;
    return ntohs(local.sin_port);
}

uint64_t scanner_now_ms(void)
{
#ifdef _WIN32
    return GetTickCount64();
#else
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000 + (uint64_t)t.tv_nsec / 1000000;
#endif
}

void scanner_sleep_ms(uint32_t ms)
{
#ifdef _WIN32
    Sleep(ms);
#else
    struct timespec t = {(time_t)(ms / 1000), (long)(ms % 1000) * 1000000};
    nanosleep(&t, NULL);
#endif
}
