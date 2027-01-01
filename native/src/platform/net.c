#include "common.h"
#include "platform/net.h"
#include "platform/linebuf.h"

static SOCKET g_sock = INVALID_SOCKET;
static wd_linebuf g_rx;

int wd_net_startup(void) {
    WSADATA wsa;
    return WSAStartup(MAKEWORD(2, 2), &wsa) == 0;
}

int wd_net_active(void) {
    return g_sock != INVALID_SOCKET;
}

int wd_net_connect(uint16_t port) {
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) return 0;
    struct sockaddr_in sa;
    memset(&sa, 0, sizeof(sa));
    sa.sin_family = AF_INET;
    sa.sin_port = htons(port);
    sa.sin_addr.s_addr = inet_addr("127.0.0.1");
    if (connect(s, (struct sockaddr *)&sa, sizeof(sa)) != 0) {
        closesocket(s);
        return 0;
    }
    int one = 1;
    setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (const char *)&one, sizeof(one));
    DWORD tmo = 1000;
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, (const char *)&tmo, sizeof(tmo));
    wd_linebuf_init(&g_rx);
    g_sock = s;
    return 1;
}

int wd_net_send(const char *data, size_t len) {
    if (g_sock == INVALID_SOCKET) return 0;
    while (len > 0) {
        int n = send(g_sock, data, (int)(len > 60000 ? 60000 : len), 0);
        if (n <= 0) return 0;
        data += n;
        len -= (size_t)n;
    }
    return 1;
}

int wd_net_alive(void) {
    if (g_sock == INVALID_SOCKET) return 0;
    fd_set rfds;
    FD_ZERO(&rfds);
    FD_SET(g_sock, &rfds);
    struct timeval tv;
    tv.tv_sec = 0;
    tv.tv_usec = 0;
    int r = select(0, &rfds, NULL, NULL, &tv);
    if (r < 0) return 0;
    if (r > 0 && FD_ISSET(g_sock, &rfds)) {
        char buf[1024];
        int n = recv(g_sock, buf, sizeof(buf), 0);
        if (n <= 0) return 0;
        wd_linebuf_push(&g_rx, buf, (size_t)n);
    }
    return 1;
}

int wd_net_take_line(char *out, size_t cap) {
    return wd_linebuf_take(&g_rx, out, cap);
}

void wd_net_close(void) {
    if (g_sock != INVALID_SOCKET) {
        closesocket(g_sock);
        g_sock = INVALID_SOCKET;
    }
    wd_linebuf_init(&g_rx);
}
