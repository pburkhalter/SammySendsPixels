#include "httpctl.h"
#include "log.h"

#include <arpa/inet.h>
#include <ctype.h>
#include <errno.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

typedef struct {
    const amb_config *cfg;
    amb_sender *senders[AMB_MAX_SENDERS];
    int nstrips;
} httpctl_ctx;

/* Sticky "scene mode" per strip: the main loop skips sender_update while set,
   so a pause survives the next captured frame. */
static volatile int g_hold[AMB_MAX_SENDERS];

int httpctl_hold(int strip)
{
    return strip >= 0 && strip < AMB_MAX_SENDERS ? g_hold[strip] : 0;
}

static void reply(int fd, int code, const char *body)
{
    char hdr[256];
    int n = snprintf(hdr, sizeof(hdr),
                     "HTTP/1.1 %d %s\r\nContent-Type: application/json\r\n"
                     "Content-Length: %zu\r\nConnection: close\r\n\r\n",
                     code, code == 200 ? "OK" : (code == 401 ? "Unauthorized" : "Not Found"),
                     strlen(body));
    if (n > 0)
        (void)!write(fd, hdr, (size_t)n);
    (void)!write(fd, body, strlen(body));
}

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
    return strncmp(h, c->ctl_token, strlen(c->ctl_token)) == 0;
}

static int has(const char *hay, const char *needle)
{
    return hay && strstr(hay, needle) != NULL;
}

static void handle_query(httpctl_ctx *ctx, int fd, const char *method, const char *path,
                         const char *query, const char *body)
{
    if (!strcmp(method, "GET") && !strcmp(path, "/status")) {
        char out[1024];
        int n = snprintf(out, sizeof(out), "{\"count\":%d,\"strips\":[", ctx->nstrips);
        for (int i = 0; i < ctx->nstrips; i++) {
            int paused = ctx->senders[i] ? ctx->senders[i]->paused : 0;
            n += snprintf(out + n, sizeof(out) - (size_t)n,
                          "%s{\"strip\":%d,\"state\":\"%s\",\"paused\":%d,\"host\":\"%s\"}",
                          i ? "," : "", i + 1, paused ? "paused" : "running", paused,
                          ctx->cfg ? "" : "");
        }
        snprintf(out + n, sizeof(out) - (size_t)n, "]}\n");
        reply(fd, 200, out);
        return;
    }
    if (!strcmp(method, "POST")) {
        int scene = has(body, "scene") || !strcmp(path, "/pause") || has(query, "scene");
        int ambi = has(body, "ambilight") || !strcmp(path, "/resume") || has(query, "ambilight");
        if (!strcmp(path, "/mode") || !strcmp(path, "/pause") || !strcmp(path, "/resume")) {
            if (!scene && !ambi) {
                reply(fd, 404, "{\"error\":\"mode missing\"}\n");
                return;
            }
            int which = 0; /* 0 = all strips */
            const char *q = strstr(query, "strip=");
            if (q)
                which = atoi(q + 6);
            for (int i = 0; i < ctx->nstrips; i++) {
                if (which && which != i + 1)
                    continue;
                if (!ctx->senders[i])
                    continue;
                if (scene) {
                    g_hold[i] = 1;
                    sender_pause(ctx->senders[i]);
                } else {
                    g_hold[i] = 0;
                }
            }
            reply(fd, 200, scene ? "{\"mode\":\"scene\"}\n" : "{\"mode\":\"ambilight\"}\n");
            return;
        }
    }
    reply(fd, 404, "{\"error\":\"not found\"}\n");
}

static void *serve(void *arg)
{
    httpctl_ctx *ctx = arg;
    struct sockaddr_in sa;
    memset(&sa, 0, sizeof(sa));
    sa.sin_family = AF_INET;
    sa.sin_port = htons((uint16_t)ctx->cfg->ctl_port);
    if (inet_pton(AF_INET, ctx->cfg->ctl_bind, &sa.sin_addr) != 1)
        sa.sin_addr.s_addr = htonl(INADDR_ANY);
    int fd = socket(AF_INET, SOCK_STREAM, 0);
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
    log_msg(LOG_INFO, "control: listening on http://%s:%d (%d strips)", ctx->cfg->ctl_bind,
            ctx->cfg->ctl_port, ctx->nstrips);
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
            char method[8] = "", target[320] = "", path[256] = "";
            sscanf(buf, "%7s %319s", method, target);
            /* separate the query string: "/mode?strip=2" -> path "/mode" + query */
            char *q = strchr(target, '?');
            snprintf(path, sizeof(path), "%s", target);
            char query[128] = "";
            if (q) {
                path[q - target] = 0;
                snprintf(query, sizeof(query), "%s", q + 1);
            }
            char *hdr_end = strstr(buf, "\r\n\r\n");
            if (!authorized(ctx->cfg, buf))
                reply(c, 401, "{\"error\":\"unauthorized\"}\n");
            else
                handle_query(ctx, c, method, path, query, hdr_end ? hdr_end + 4 : "");
        }
        close(c);
    }
    return NULL;
}

int httpctl_start(const amb_config *c, amb_sender **senders, int nstrips)
{
    if (c->ctl_port <= 0)
        return 0;
    httpctl_ctx *ctx = calloc(1, sizeof(*ctx));
    if (!ctx)
        return -1;
    ctx->cfg = c;
    ctx->nstrips = nstrips > AMB_MAX_SENDERS ? AMB_MAX_SENDERS : nstrips;
    for (int i = 0; i < ctx->nstrips; i++)
        ctx->senders[i] = senders[i];
    pthread_t th;
    if (pthread_create(&th, NULL, serve, ctx)) {
        free(ctx);
        return -1;
    }
    pthread_detach(th);
    return 0;
}
