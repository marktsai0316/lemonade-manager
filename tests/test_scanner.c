/* Uses free ports on 127.0.0.1 only, so a running Lemonade is not affected. */
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#define close_socket closesocket
typedef int socklen_t;
#else
#define _POSIX_C_SOURCE 200809L
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#define close_socket close
typedef int SOCKET;
#endif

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

static bool parse(const char *text, char *hostname, uint16_t *port)
{
    return scanner_parse_beacon(text, strlen(text), hostname, port);
}

static void test_parser(void)
{
    char h[SCANNER_HOSTNAME_SIZE];
    uint16_t port = 0;
    const char *good = "{\"service\":\"lemonade\",\"hostname\":\"MY-PC\",\"url\":\"http://192.168.1.10:13305/api/v1/\"}";
    CHECK(parse(good, h, &port) && strcmp(h, "MY-PC") == 0 && port == 13305);
    /* every truncated packet must be rejected */
    for (size_t n = 0; n < strlen(good); n++) CHECK(!scanner_parse_beacon(good, n, h, &port));

    CHECK(parse("{ \"extra\": [1, {\"a\": null}], \"url\": \"http://[::1]:8080/\", \"service\": \"lemonade\" }", h, &port));
    CHECK(port == 8080 && h[0] == '\0');
    CHECK(parse("{\"service\":\"lemonade\",\"hostname\":\"\\u6ab8\\ud83c\\udf4b\\\"\",\"url\":\"http://a:1\"}", h, &port));
    CHECK(strcmp(h, "\xE6\xAA\xB8\xF0\x9F\x8D\x8B\"") == 0);

    CHECK(!parse("{\"service\":\"other\",\"url\":\"http://a:1/\"}", h, &port));
    CHECK(!parse("{\"service\":\"lemonade\",\"url\":\"http://a/\"}", h, &port));
    CHECK(!parse("{\"service\":\"lemonade\",\"url\":\"http://a:0/\"}", h, &port));
    CHECK(!parse("{\"service\":\"lemonade\",\"url\":\"http://a:65536/\"}", h, &port));
    CHECK(!parse("{\"service\":\"lemonade\",\"url\":\"http://[::1]/\"}", h, &port));
    CHECK(!parse("{\"service\":\"lemonade\",\"url\":\"ftp://a:1/\"}", h, &port));
    CHECK(!parse("{\"service\":\"lemonade\",\"url\":\"http://a:1/\"} x", h, &port));
    CHECK(!parse("[[[[[[[[[[[[[[[[", h, &port));

    /* a long name is cut without splitting a character */
    char text[512] = "{\"service\":\"lemonade\",\"url\":\"http://a:1/\",\"hostname\":\"";
    for (int i = 0; i < 40; i++) strcat(text, "\xE6\xAA\xB8");
    strcat(text, "\"}");
    CHECK(parse(text, h, &port) && strlen(h) == 63);
}

static struct sockaddr_in loopback(uint16_t port)
{
    struct sockaddr_in a;
    memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    a.sin_port = htons(port);
    return a;
}

static void send_beacon(SOCKET s, uint16_t to_port, const char *hostname, uint16_t server_port)
{
    char text[256];
    struct sockaddr_in to = loopback(to_port);
    snprintf(text, sizeof(text), "{\"service\":\"lemonade\",\"hostname\":\"%s\",\"url\":\"http://10.9.8.7:%u/api/v1/\"}",
             hostname, (unsigned)server_port);
    sendto(s, text, (int)strlen(text), 0, (struct sockaddr *)&to, sizeof(to));
}

/* Real time drives the sockets; "now" is only the clock the scanner sees. */
static void poll_until_checked(scanner_t *s, size_t count, uint64_t now)
{
    for (int i = 0; i < 400; i++) {
        bool done = s->count == count;
        scanner_poll(s, now);
        for (size_t k = 0; k < s->count; k++) done = done && s->servers[k].state != SERVER_CHECKING;
        if (done) return;
        scanner_sleep_ms(10);
    }
}

static void test_network(void)
{
    static scanner_t s, second;
    CHECK(scanner_open(&s, 0));
    uint16_t beacon_port = scanner_port(&s);

    /* one port that accepts connections, and one that is certainly closed */
    SOCKET listener = socket(AF_INET, SOCK_STREAM, 0);
    SOCKET closed = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in a = loopback(0), b = loopback(0);
    socklen_t size = sizeof(a);
    CHECK(bind(listener, (struct sockaddr *)&a, sizeof(a)) == 0 && listen(listener, 5) == 0);
    CHECK(bind(closed, (struct sockaddr *)&b, sizeof(b)) == 0);
    getsockname(listener, (struct sockaddr *)&a, &size);
    size = sizeof(b);
    getsockname(closed, (struct sockaddr *)&b, &size);
    uint16_t open_port = ntohs(a.sin_port), closed_port = ntohs(b.sin_port);

    SOCKET sender = socket(AF_INET, SOCK_DGRAM, 0);
    send_beacon(sender, beacon_port, "open", open_port);
    send_beacon(sender, beacon_port, "closed", closed_port);
    send_beacon(sender, beacon_port, "open", open_port); /* duplicate */
    /* the same server, heard through another address of this machine */
    SOCKET other = socket(AF_INET, SOCK_DGRAM, 0);
    struct sockaddr_in other_address = loopback(0);
    other_address.sin_addr.s_addr = htonl(INADDR_LOOPBACK + 1);
    CHECK(bind(other, (struct sockaddr *)&other_address, sizeof(other_address)) == 0);
    send_beacon(other, beacon_port, "open", open_port);
    close_socket(other);
    poll_until_checked(&s, 2, 1000);
    if (s.count == 2) {
        CHECK(s.servers[0].state == SERVER_REACHABLE && s.servers[1].state == SERVER_UNREACHABLE);
        CHECK(strcmp(s.servers[0].ip, "127.0.0.1") == 0); /* sender, not 10.9.8.7 */
        CHECK(s.servers[0].is_local);
    } else {
        CHECK(!"expected two servers");
    }

    /* a server that stops sending beacons disappears; the other one stays */
    send_beacon(sender, beacon_port, "open", open_port);
    scanner_sleep_ms(50);
    scanner_poll(&s, 1000 + SCANNER_EXPIRE_MS - 1);
    CHECK(s.count == 2);
    scanner_poll(&s, 1000 + SCANNER_EXPIRE_MS);
    CHECK(s.count == 1 && strcmp(s.servers[0].hostname, "open") == 0);

    /* the list is bounded */
    for (int i = 0; i < SCANNER_MAX_SERVERS + 10; i++) {
        send_beacon(sender, beacon_port, "many", (uint16_t)(20000 + i));
        scanner_poll(&s, 12000);
    }
    CHECK(s.count == SCANNER_MAX_SERVERS);

    /* other programs can listen on the same port */
    CHECK(scanner_open(&second, beacon_port));
    scanner_close(&second);

    close_socket(sender);
    close_socket(closed);
    close_socket(listener);
    scanner_close(&s);
    CHECK(s.count == 0);
}

int main(void)
{
    test_parser();
    test_network();
    printf(failures ? "%d check(s) failed\n" : "All tests passed\n", failures);
    return failures != 0;
}
