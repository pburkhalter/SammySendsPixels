#include "output.h"
#include "log.h"
#include "timeutil.h"

#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

int ddp_build(uint8_t *buf, size_t buflen, uint8_t seq, uint8_t dest, uint32_t offset,
              const uint8_t *data, uint16_t len)
{
    if (len > DDP_MAX_DATA || buflen < (size_t)DDP_HEADER_LEN + len)
        return -1;
    buf[0] = DDP_FLAGS_VER1 | DDP_FLAGS_PUSH;
    buf[1] = seq & 0x0F;
    buf[2] = DDP_TYPE_RGB8;
    buf[3] = dest;
    buf[4] = (uint8_t)(offset >> 24);
    buf[5] = (uint8_t)(offset >> 16);
    buf[6] = (uint8_t)(offset >> 8);
    buf[7] = (uint8_t)offset;
    buf[8] = (uint8_t)(len >> 8);
    buf[9] = (uint8_t)len;
    memcpy(buf + DDP_HEADER_LEN, data, len);
    return DDP_HEADER_LEN + len;
}

#define DDP_REOPEN_AFTER 10 /* consecutive send errors before reopening */

static void ddp_close(amb_output *o);

static int ddp_reopen(amb_output *o)
{
    ddp_close(o);
    o->fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (o->fd < 0) {
        log_msg(LOG_WARN, "socket: %s", strerror(errno));
        return -1;
    }
    return 0;
}

static int ddp_send(amb_output *o, const uint8_t *pixels, int leds)
{
    uint8_t pkt[DDP_HEADER_LEN + DDP_MAX_DATA];
    if (o->fd < 0 && ddp_reopen(o)) {
        o->errors++;
        return -1;
    }
    /* Sequence 1..15; per the spec, 0 means "not used". */
    o->seq = (uint8_t)(o->seq % 15 + 1);
    int n = ddp_build(pkt, sizeof(pkt), o->seq, o->dest, o->offset, pixels, (uint16_t)(leds * 3));
    if (n < 0)
        return -1;
    ssize_t r = sendto(o->fd, pkt, (size_t)n, 0, (const struct sockaddr *)&o->addr,
                       sizeof(o->addr));
    if (r != n) {
        o->errors++;
        if (++o->consecutive_errors == 1 || o->consecutive_errors % 100 == 0)
            log_msg(LOG_WARN, "sendto %s: %s (%d errors in a row)", inet_ntoa(o->addr.sin_addr),
                    r < 0 ? strerror(errno) : "incomplete", o->consecutive_errors);
        /* Network gone (e.g. Wi-Fi reconnect): reopen the socket, then keep trying. */
        if (o->consecutive_errors % DDP_REOPEN_AFTER == 0)
            ddp_reopen(o);
        return -1;
    }
    if (o->consecutive_errors)
        log_msg(LOG_INFO, "sending succeeded again after %d errors", o->consecutive_errors);
    o->consecutive_errors = 0;
    o->sent++;
    return 0;
}

static void ddp_close(amb_output *o)
{
    if (o->fd >= 0)
        close(o->fd);
    o->fd = -1;
}

static int mock_send(amb_output *o, const uint8_t *pixels, int leds)
{
    /* One log line with the zone colors (every leds_per_zone-th LED), at most
     * twice per second so the send rate does not flood the log. */
    double now = now_ms();
    if (o->sent && now - o->last_log_ms < 500) {
        o->sent++;
        return 0;
    }
    o->last_log_ms = now;
    char line[8 * 480 + 32];
    int pos = snprintf(line, sizeof(line), "mock #%lu:", o->sent);
    int step = o->group > 0 ? o->group : 1;
    for (int i = 0; i < leds && pos < (int)sizeof(line) - 8; i += step)
        pos += snprintf(line + pos, sizeof(line) - pos, " %02x%02x%02x", pixels[i * 3],
                        pixels[i * 3 + 1], pixels[i * 3 + 2]);
    log_msg(LOG_INFO, "%s", line);
    o->sent++;
    return 0;
}

static void mock_close(amb_output *o)
{
    (void)o;
}

int output_open(amb_output *o, const amb_config *c)
{
    memset(o, 0, sizeof(*o));
    o->fd = -1;
    if (!strcmp(c->driver, "mock")) {
        o->name = "mock";
        o->send = mock_send;
        o->close = mock_close;
        o->group = c->leds_per_zone;
        return 0;
    }
    o->name = "ddp";
    o->send = ddp_send;
    o->close = ddp_close;
    o->dest = (uint8_t)c->destination_id;
    o->offset = (uint32_t)c->offset * 3; /* pixels -> bytes */

    struct sockaddr_in *sa = &o->addr;
    sa->sin_family = AF_INET;
    sa->sin_port = htons((uint16_t)c->port);
    if (inet_pton(AF_INET, c->host, &sa->sin_addr) != 1) {
        log_msg(LOG_ERROR, "output.host '%s' is not an IPv4 address", c->host);
        return -1;
    }
    /* A missing socket at startup is no reason to abort; ddp_send retries. */
    ddp_reopen(o);
    return 0;
}
