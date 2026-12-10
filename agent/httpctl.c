#include "httpctl.h"
#include "log.h"

#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <sys/socket.h>
#include <unistd.h>

/* Sticky "scene mode": set by the HTTP control, read by the main loop so the
   pause survives the next captured frame. */
static volatile int g_hold;

int httpctl_hold(void)
{
    return g_hold;
}

typedef struct {
    const amb_config *cfg;
    amb_sender *snd;
} httpctl_ctx;

static void reply(int fd, int code, const char *body)
{
    char hdr[256];
    int n = snprintf(hdr, sizeof(hdr),
                     "HTTP/1.1 %d %s\r\nContent-Type: application/json\r\n"
                     "Content-Length: %zu\r\nConnection: close\r\n\r\n",
                     code, code == 200 ? "OK" : "Not Found", strlen(body));
    if (n > 0)
        (void)!write(fd, hdr, (size_t)n);
    (void)!write(fd, body, strlen(body));
}

/* Case-insensitive substring search (strcasestr is not in C11). */
static const char *icontains(const char *hay, const char *needle)
{
    size_t n = strlen(needle);
    for (const char *p = hay; *p; p++) {
        size_t i = 0;
        while (i < n && p[i] && tolower((unsigned char)p[i]) == tolower((unsigned char)needle[i]))
            i++;
        if (i == n)
            return p;
    }
    return NULL;
}

/* With [control] token set, every request must carry X-Amb-Token: <token>. */
static int authorized(const amb_config *c, const char *req)
{
    if (!c->ctl_token[0])
        return 1;
    const char *h = icontains(req, "x-amb-token:");
    if (!h)
        return 0;
    h += strlen("x-amb-token:");
    while (*h == ' ' || *h == '\t')
        h++;
    size_t n = strlen(c->ctl_token);
    return strncmp(h, c->ctl_token, n) == 0;
}

static int has(const char *hay, const char *needle)
{
    return hay && strstr(hay, needle) != NULL;
}

static void handle(httpctl_ctx *ctx, int fd, const char *method, const char *path, const char *body)
{
    if (!strcmp(method, "GET") && !strcmp(path, "/status")) {
        char out[256];
        int paused = ctx->snd ? ctx->snd->paused : 0;
        snprintf(out, sizeof(out), "{\"state\":\"%s\",\"paused\":%d,\"host\":\"%s\"}\n",
                 paused ? "paused" : "running", paused, ctx->cfg->host);
        reply(fd, 200, out);
        return;
    }
    if (!strcmp(method, "POST")) {
        int scene = has(body, "scene") || has(path, "scene") || !strcmp(path, "/pause");
        int ambi = has(body, "ambilight") || has(path, "ambilight") || !strcmp(path, "/resume");
        if (!strcmp(path, "/mode") && (scene || ambi)) {
            if (scene) {
                g_hold = 1;
                sender_pause(ctx->snd);
            } else {
                g_hold = 0;
            }
            reply(fd, 200, scene ? "{\"mode\":\"scene\"}\n" : "{\"mode\":\"ambilight\"}\n");
            return;
        }
        if (!strcmp(path, "/pause")) {
            g_hold = 1;
            sender_pause(ctx->snd);
            reply(fd, 200, "{\"mode\":\"scene\"}\n");
            return;
        }
        if (!strcmp(path, "/resume")) {
            g_hold = 0;
            reply(fd, 200, "{\"mode\":\"ambilight\"}\n");
            return;
        }
    }
    reply(fd, 404, "{\"error\":\"not found\"}\n");
}

static void *serve(void *arg)
{
    httpctl_ctx *ctx = arg;
    int fd = -1;
    struct sockaddr_in sa;
    memset(&sa, 0, sizeof(sa));
    sa.sin_family = AF_INET;
    sa.sin_port = htons((uint16_t)ctx->cfg->ctl_port);
    if (inet_pton(AF_INET, ctx->cfg->ctl_bind, &sa.sin_addr) != 1)
        sa.sin_addr.s_addr = htonl(INADDR_ANY);
    fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0)
        return NULL;
    int one = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    if (bind(fd, (struct sockaddr *)&sa, sizeof(sa)) || listen(fd, 8)) {
        log_msg(LOG_WARN, "control: bind %s:%d failed: %s", ctx->cfg->ctl_bind,
                ctx->cfg->ctl_port, strerror(errno));
        close(fd);
        return NULL;
    }
    log_msg(LOG_INFO, "control: listening on http://%s:%d", ctx->cfg->ctl_bind, ctx->cfg->ctl_port);
    for (;;) {
        struct sockaddr_in peer;
        socklen_t plen = sizeof(peer);
        int c = accept(fd, (struct sockaddr *)&peer, &plen);
        if (c < 0) {
            if (errno == EINTR)
                continue;
            break;
        }
        char buf[4096];
        ssize_t n = read(c, buf, sizeof(buf) - 1);
        if (n > 0) {
            buf[n] = 0;
            char method[8] = "", path[160] = "";
            sscanf(buf, "%7s %159s", method, path);
            char *hdr_end = strstr(buf, "\r\n\r\n");
            if (!authorized(ctx->cfg, buf)) {
                reply(c, 401, "{\"error\":\"unauthorized\"}\n");
            } else {
                handle(ctx, c, method, path, hdr_end ? hdr_end + 4 : "");
            }
        }
        close(c);
    }
    return NULL;
}

int httpctl_start(const amb_config *c, amb_sender *snd)
{
    if (c->ctl_port <= 0)
        return 0;
    httpctl_ctx *ctx = calloc(1, sizeof(*ctx));
    if (!ctx)
        return -1;
    ctx->cfg = c;
    ctx->snd = snd;
    pthread_t th;
    if (pthread_create(&th, NULL, serve, ctx)) {
        free(ctx);
        return -1;
    }
    pthread_detach(th);
    return 0;
}
