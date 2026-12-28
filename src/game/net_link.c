#include "game/net_link.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <windows.h>
#define close_socket closesocket
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
typedef int SOCKET;
#define INVALID_SOCKET (-1)
#define close_socket close
#endif

enum { MAX_PEERS = 3 }; /* the game allows four consoles */

/* In front of every frame. The last byte is the format's version. */
static const u8 mark[8] = {'1', '0', '8', '0', 'L', 'A', 'N', 1};

struct NetLink {
    SOCKET socket;
    struct sockaddr_in peers[MAX_PEERS];
    u32 count;
    u64 origin_cycles, origin_ns; /* the same moment on both clocks, for pacing */
    u64 pace_at;
    bool log;
};

/* --- Time --------------------------------------------------------------- */

static u64 now_ns(void)
{
#ifdef _WIN32
    LARGE_INTEGER count, rate;
    QueryPerformanceCounter(&count);
    QueryPerformanceFrequency(&rate);
    const u64 ticks = (u64)count.QuadPart, hz = (u64)rate.QuadPart;
    return ticks / hz * 1000000000u + ticks % hz * 1000000000u / hz;
#else
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (u64)t.tv_sec * 1000000000u + (u64)t.tv_nsec;
#endif
}

static void sleep_ns(u64 ns)
{
#ifdef _WIN32
    Sleep((DWORD)(ns / 1000000u));
#else
    const struct timespec t = {.tv_sec = (time_t)(ns / 1000000000u), .tv_nsec = (long)(ns % 1000000000u)};
    nanosleep(&t, NULL);
#endif
}

void net_link_pace(NetLink* link, u64 cycles, u64 cycles_per_second)
{
    if (cycles < link->pace_at) return;
    link->pace_at = cycles + cycles_per_second / 1000;
    const u64 now = now_ns(), ran = cycles - link->origin_cycles;
    const u64 due = link->origin_ns + ran / cycles_per_second * 1000000000u +
                    ran % cycles_per_second * 1000000000u / cycles_per_second;
    if (due > now) {
        if (due - now >= 1000000u) sleep_ns(due - now);
    } else if (!link->origin_ns || now - due > 100000000u) { /* too far behind to catch up */
        link->origin_ns = now;
        link->origin_cycles = cycles;
    }
}

void net_link_random_mac(u8 mac[NET_MAC_SIZE])
{
    /* Two copies started together still differ in process number. */
#ifdef _WIN32
    const u64 process = GetCurrentProcessId();
#else
    const u64 process = (u64)getpid();
#endif
    u64 x = ((u64)time(NULL) << 32 ^ now_ns()) + process * 0x9E3779B97F4A7C15u;
    x = (x ^ x >> 30) * 0xBF58476D1CE4E5B9u;
    x = (x ^ x >> 27) * 0x94D049BB133111EBu;
    x ^= x >> 31;
    const u8 result[NET_MAC_SIZE] = {0x00, 0x09, 0xBF, (u8)x, (u8)(x >> 8), (u8)(x >> 16)};
    memcpy(mac, result, sizeof result);
}

/* --- Addresses ---------------------------------------------------------- */

static bool is_loopback(u32 ip) { return ip >> 24 == 127; }

/* RFC 1918 and RFC 3927: addresses that never leave the local network. */
static bool is_local(u32 ip)
{
    return is_loopback(ip) || ip >> 24 == 10 || ip >> 20 == 0xAC1 || ip >> 16 == 0xC0A8 || ip >> 16 == 0xA9FE;
}

static bool parse_peer(const char* text, size_t length, struct sockaddr_in* peer)
{
    char copy[32];
    unsigned part[4], port = NET_LINK_PORT;
    int used = 0;
    if (length >= sizeof copy) return false;
    memcpy(copy, text, length);
    copy[length] = 0;
    if (strspn(copy, "0123456789.:") != length) return false;
    if (sscanf(copy, "%3u.%3u.%3u.%3u%n", &part[0], &part[1], &part[2], &part[3], &used) != 4) return false;
    if (part[0] > 255 || part[1] > 255 || part[2] > 255 || part[3] > 255) return false;
    if (copy[used]) {
        int port_used = 0;
        if (sscanf(copy + used, ":%5u%n", &port, &port_used) != 1 || copy[used + port_used]) return false;
        if (port < 1 || port > 65535) return false;
    }
    *peer = (struct sockaddr_in){.sin_family = AF_INET, .sin_port = htons((u16)port)};
    peer->sin_addr.s_addr = htonl(part[0] << 24 | part[1] << 16 | part[2] << 8 | part[3]);
    return true;
}

static bool parse_peers(NetLink* link, const char* text)
{
    for (;;) {
        const size_t length = strcspn(text, ",");
        if (link->count == MAX_PEERS) return fputs("--lan takes at most 3 addresses\n", stderr), false;
        struct sockaddr_in* peer = &link->peers[link->count];
        if (!parse_peer(text, length, peer)) {
            fprintf(stderr, "--lan needs addresses like 192.168.1.20 or 127.0.0.1:10801, not \"%.*s\"\n",
                    (int)length, text);
            return false;
        }
        if (!is_local(ntohl(peer->sin_addr.s_addr))) {
            fprintf(stderr, "--lan is for the local network only, not for %.*s\n", (int)length, text);
            return false;
        }
        link->count++;
        if (!text[length]) return true;
        text += length + 1;
    }
}

/* --- The socket --------------------------------------------------------- */

static bool set_nonblocking(SOCKET s)
{
#ifdef _WIN32
    u_long on = 1;
    return ioctlsocket(s, FIONBIO, &on) == 0;
#else
    return fcntl(s, F_SETFL, O_NONBLOCK) == 0;
#endif
}

NetLink* net_link_open(const char* peers, u16 port)
{
#ifdef _WIN32
    WSADATA data;
    if (WSAStartup(MAKEWORD(2, 2), &data) != 0) return fputs("Windows networking did not start\n", stderr), NULL;
#endif
    NetLink* link = calloc(1, sizeof *link);
    if (!link) return NULL;
    link->socket = INVALID_SOCKET;
    link->log = getenv("GAME_LOG_NET");
    if (!parse_peers(link, peers)) return net_link_close(link), NULL;
    bool here = true; /* then nobody else can reach the port */
    for (u32 i = 0; i < link->count; i++) here &= is_loopback(ntohl(link->peers[i].sin_addr.s_addr));
    struct sockaddr_in own = {.sin_family = AF_INET, .sin_port = htons(port)};
    own.sin_addr.s_addr = htonl(here ? INADDR_LOOPBACK : INADDR_ANY);
    link->socket = socket(AF_INET, SOCK_DGRAM, 0);
    if (link->socket == INVALID_SOCKET || !set_nonblocking(link->socket) ||
        bind(link->socket, (struct sockaddr*)&own, sizeof own) != 0) {
        fprintf(stderr, "UDP port %u cannot be used; is another copy running? --lan-port takes another one\n", port);
        net_link_close(link);
        return NULL;
    }
    return link;
}

void net_link_close(NetLink* link)
{
    if (!link) return;
    if (link->socket != INVALID_SOCKET) close_socket(link->socket);
    free(link);
#ifdef _WIN32
    WSACleanup();
#endif
}

/* For GAME_LOG_NET: who, what kind, and the addresses of IPv4 packets. */
static void log_frame(const NetLink* link, const char* what, const u8* f, u32 size)
{
    if (!link->log) return;
    fprintf(stderr, "[net] %s %4u bytes %02X%02X%02X > %02X%02X%02X type %02X%02X", what, size, f[9], f[10], f[11],
            f[3], f[4], f[5], f[12], f[13]);
    if (f[12] == 8 && f[13] == 0 && size >= 38)
        fprintf(stderr, " protocol %u, %u.%u.%u.%u > %u.%u.%u.%u, ports %u > %u", f[23], f[26], f[27], f[28], f[29],
                f[30], f[31], f[32], f[33], f[34] << 8 | f[35], f[36] << 8 | f[37]);
    fputc('\n', stderr);
}

/* Every copy gets every frame; the adapters pick out their own. */
static void send_frame(void* user, const u8* frame, u32 size)
{
    NetLink* link = user;
    u8 packet[sizeof mark + NET_FRAME_MAX];
    if (size > NET_FRAME_MAX) return;
    log_frame(link, "out", frame, size);
    memcpy(packet, mark, sizeof mark);
    memcpy(packet + sizeof mark, frame, size);
    for (u32 i = 0; i < link->count; i++) /* a lost packet is normal; the game asks again */
        (void)sendto(link->socket, (const char*)packet, (int)(sizeof mark + size), 0,
                     (const struct sockaddr*)&link->peers[i], sizeof link->peers[i]);
}

static bool is_peer(const NetLink* link, const struct sockaddr_in* from)
{
    for (u32 i = 0; i < link->count; i++) {
        if (from->sin_family == AF_INET && from->sin_addr.s_addr == link->peers[i].sin_addr.s_addr &&
            from->sin_port == link->peers[i].sin_port) return true;
    }
    return false;
}

static u32 receive_frame(void* user, u8 frame[NET_FRAME_MAX])
{
    NetLink* link = user;
    for (u32 i = 0; i < 32; i++) { /* skips packets that are not for us */
        u8 packet[sizeof mark + NET_FRAME_MAX + 1]; /* one more, to notice packets that are too long */
        struct sockaddr_in from = {0};
#ifdef _WIN32
        int from_size = sizeof from;
#else
        socklen_t from_size = sizeof from;
#endif
        const int size = (int)recvfrom(link->socket, (char*)packet, sizeof packet, 0, (struct sockaddr*)&from, &from_size);
#ifdef _WIN32
        /* Reports packets that nobody took, and ones that are too long. */
        if (size < 0 && (WSAGetLastError() == WSAECONNRESET || WSAGetLastError() == WSAEMSGSIZE)) continue;
#endif
        if (size < 0) return 0;
        if (!is_peer(link, &from) || size < (int)(sizeof mark + NET_FRAME_MIN) || size == (int)sizeof packet) continue;
        if (memcmp(packet, mark, sizeof mark) != 0) continue;
        memcpy(frame, packet + sizeof mark, (size_t)size - sizeof mark);
        log_frame(link, "in ", frame, (u32)size - (u32)sizeof mark);
        return (u32)size - (u32)sizeof mark;
    }
    return 0;
}

NetCable net_link_cable(NetLink* link)
{
    return (NetCable){link, send_frame, receive_frame};
}
