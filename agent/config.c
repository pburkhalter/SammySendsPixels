#include "config.h"
#include "log.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void config_defaults(amb_config *c)
{
    memset(c, 0, sizeof(*c));
    c->fps = 10.0;
    c->idle_fps = 2.0;
    c->idle_after_s = 10;
    c->stats_interval_s = 10;
    c->log_max_kb = 1024;
    snprintf(c->log_level, sizeof(c->log_level), "info");
    snprintf(c->status_file, sizeof(c->status_file), "/tmp/ambilight/status");
    snprintf(c->pid_file, sizeof(c->pid_file), "/tmp/ambilight/agent.pid");
    snprintf(c->log_file, sizeof(c->log_file), "/tmp/ambilight/agent.log");

#ifdef HOST
    snprintf(c->method, sizeof(c->method), "file");
#else
    snprintf(c->method, sizeof(c->method), "busctl");
#endif
    snprintf(c->busctl, sizeof(c->busctl), "/usr/bin/busctl");
    snprintf(c->gdbus, sizeof(c->gdbus), "/usr/bin/gdbus");
    c->width = 320;
    c->height = 180;
    c->jpeg_quality = 60;
    snprintf(c->dir, sizeof(c->dir), "/tmp");
    snprintf(c->file_name, sizeof(c->file_name), "amb_frame");
    c->timeout_ms = 2000;
    c->backoff_min_ms = 200;
    c->backoff_max_ms = 5000;
    c->standby_after_failures = 5;

    c->left = 7;
    c->top = 24;
    c->right = 7;
    c->bottom = 0;
    c->corner_zones = 0;
    c->start = CORNER_BL;
    c->clockwise = 1;
    c->leds_per_zone = 3;
    c->scale_width = 96;
    c->scale_height = 54;
    c->depth = 0.12;
    snprintf(c->topology_mode, sizeof(c->topology_mode), "sides");
    c->region[0] = 0;
    c->columns = 0;

    c->gamma = 2.2;
    snprintf(c->gamma_mode, sizeof(c->gamma_mode), "power");
    c->gamma_linear = 0.6;
    c->brightness = 1.0;
    c->saturation = 1.0;
    c->smoothing_ms = 100.0;
    c->black_threshold = 6.0;
    c->black_frames = 3;
    c->pad = 0;
    c->tail = 0;
    c->extend = 0;
    c->fade = 0;

    snprintf(c->driver, sizeof(c->driver), "ddp");
    snprintf(c->host, sizeof(c->host), "127.0.0.1");
    c->port = 4048;
    c->ctl_port = 0;
    snprintf(c->ctl_bind, sizeof(c->ctl_bind), "0.0.0.0");
    c->ctl_token[0] = 0;
    c->strip_count = 1;
    for (int i = 0; i < AMB_MAX_STRIPS; i++)
        c->strip[i].enabled = 0;
    c->rate_hz = 50.0;
    c->destination_id = 1;
    c->offset = 0;
}

int config_zone_count(const amb_config *c)
{
    if (!strcmp(c->topology_mode, "average"))
        return 1;
    if (!strcmp(c->topology_mode, "columns"))
        return c->columns;
    int sides[4] = {c->left, c->top, c->right, c->bottom};
    int n = c->left + c->top + c->right + c->bottom;
    /* Corner i lies between side i and side i+1 (clockwise from the left). */
    for (int i = 0; i < 4; i++)
        if (sides[i] > 0 && sides[(i + 1) % 4] > 0)
            n += c->corner_zones;
    return n;
}

static char *trim(char *s)
{
    while (isspace((unsigned char)*s))
        s++;
    char *e = s + strlen(s);
    while (e > s && isspace((unsigned char)e[-1]))
        *--e = 0;
    return s;
}

/* Strips a comment outside of quotes. */
static void strip_comment(char *s)
{
    int in_str = 0;
    for (; *s; s++) {
        if (*s == '"')
            in_str = !in_str;
        else if (*s == '#' && !in_str) {
            *s = 0;
            return;
        }
    }
}

typedef enum { T_STR, T_INT, T_DBL, T_BOOL, T_CORNER, T_DIR } vtype;

typedef struct {
    const char *section, *key;
    vtype type;
    size_t off, size;
} field;

#define F(sec, k, t, m) {sec, k, t, offsetof(amb_config, m), sizeof(((amb_config *)0)->m)}

static const field fields[] = {
    F("agent", "fps", T_DBL, fps),
    F("agent", "idle_fps", T_DBL, idle_fps),
    F("agent", "idle_after_s", T_INT, idle_after_s),
    F("agent", "stats_interval_s", T_INT, stats_interval_s),
    F("agent", "log_level", T_STR, log_level),
    F("agent", "status_file", T_STR, status_file),
    F("agent", "pid_file", T_STR, pid_file),
    F("agent", "log_file", T_STR, log_file),
    F("agent", "log_max_kb", T_INT, log_max_kb),
    F("capture", "method", T_STR, method),
    F("capture", "busctl", T_STR, busctl),
    F("capture", "gdbus", T_STR, gdbus),
    F("capture", "width", T_INT, width),
    F("capture", "height", T_INT, height),
    F("capture", "jpeg_quality", T_INT, jpeg_quality),
    F("capture", "dir", T_STR, dir),
    F("capture", "file_name", T_STR, file_name),
    F("capture", "timeout_ms", T_INT, timeout_ms),
    F("capture", "backoff_min_ms", T_INT, backoff_min_ms),
    F("capture", "backoff_max_ms", T_INT, backoff_max_ms),
    F("capture", "standby_after_failures", T_INT, standby_after_failures),
    F("capture", "host_image", T_STR, host_image),
    F("topology", "left", T_INT, left),
    F("topology", "top", T_INT, top),
    F("topology", "right", T_INT, right),
    F("topology", "bottom", T_INT, bottom),
    F("topology", "corner_zones", T_INT, corner_zones),
    F("topology", "start", T_CORNER, start),
    F("topology", "direction", T_DIR, clockwise),
    F("topology", "leds_per_zone", T_INT, leds_per_zone),
    F("topology", "scale_width", T_INT, scale_width),
    F("topology", "scale_height", T_INT, scale_height),
    F("topology", "depth", T_DBL, depth),
    F("topology", "mode", T_STR, topology_mode),
    F("topology", "columns", T_INT, columns),
    F("topology", "region", T_STR, region),
    F("color", "gamma", T_DBL, gamma),
    F("color", "gamma_mode", T_STR, gamma_mode),
    F("color", "gamma_linear", T_DBL, gamma_linear),
    F("color", "brightness", T_DBL, brightness),
    F("color", "saturation", T_DBL, saturation),
    F("color", "smoothing_ms", T_DBL, smoothing_ms),
    F("color", "black_threshold", T_DBL, black_threshold),
    F("color", "black_frames", T_INT, black_frames),
    F("output", "driver", T_STR, driver),
    F("output", "host", T_STR, host),
    F("output", "port", T_INT, port),
    F("output", "rate_hz", T_DBL, rate_hz),
    F("output", "destination_id", T_INT, destination_id),
    F("output", "offset", T_INT, offset),
    F("control", "port", T_INT, ctl_port),
    F("control", "bind", T_STR, ctl_bind),
    F("control", "token", T_STR, ctl_token),
};

/* Per-strip keys for [strip2]..[strip4] (same names as the flat sections). */
typedef struct {
    const char *key;
    int type;
    size_t off;
    size_t size;
} strip_field;

static const strip_field strip_fields[] = {
    {"host", T_STR, offsetof(amb_strip, host), AMB_STR},
    {"port", T_INT, offsetof(amb_strip, port), 0},
    {"offset", T_INT, offsetof(amb_strip, offset), 0},
    {"destination_id", T_INT, offsetof(amb_strip, destination_id), 0},
    {"rate_hz", T_DBL, offsetof(amb_strip, rate_hz), 0},
    {"left", T_INT, offsetof(amb_strip, left), 0},
    {"top", T_INT, offsetof(amb_strip, top), 0},
    {"right", T_INT, offsetof(amb_strip, right), 0},
    {"bottom", T_INT, offsetof(amb_strip, bottom), 0},
    {"corner_zones", T_INT, offsetof(amb_strip, corner_zones), 0},
    {"mode", T_STR, offsetof(amb_strip, topology_mode), 16},
    {"columns", T_INT, offsetof(amb_strip, columns), 0},
    {"region", T_STR, offsetof(amb_strip, region), 64},
    {"start", T_CORNER, offsetof(amb_strip, start), 0},
    {"direction", T_DIR, offsetof(amb_strip, clockwise), 0},
    {"leds_per_zone", T_INT, offsetof(amb_strip, leds_per_zone), 0},
    {"pad", T_INT, offsetof(amb_strip, pad), 0},
    {"tail", T_INT, offsetof(amb_strip, tail), 0},
    {"extend", T_INT, offsetof(amb_strip, extend), 0},
    {"fade", T_INT, offsetof(amb_strip, fade), 0},
    {"scale_width", T_INT, offsetof(amb_strip, scale_width), 0},
    {"scale_height", T_INT, offsetof(amb_strip, scale_height), 0},
    {"depth", T_DBL, offsetof(amb_strip, depth), 0},
    {"gamma", T_DBL, offsetof(amb_strip, gamma), 0},
    {"gamma_mode", T_STR, offsetof(amb_strip, gamma_mode), 16},
    {"gamma_linear", T_DBL, offsetof(amb_strip, gamma_linear), 0},
    {"brightness", T_DBL, offsetof(amb_strip, brightness), 0},
    {"saturation", T_DBL, offsetof(amb_strip, saturation), 0},
    {"smoothing_ms", T_DBL, offsetof(amb_strip, smoothing_ms), 0},
    {"black_threshold", T_DBL, offsetof(amb_strip, black_threshold), 0},
    {"black_frames", T_INT, offsetof(amb_strip, black_frames), 0},
};

static int parse_string(const char *v, char *out, size_t outlen)
{
    size_t n = strlen(v);
    if (n < 2 || v[0] != '"' || v[n - 1] != '"')
        return -1;
    if (n - 2 >= outlen)
        return -1;
    memcpy(out, v + 1, n - 2);
    out[n - 2] = 0;
    return 0;
}

static int set_field(amb_config *c, const field *f, const char *v)
{
    char *base = (char *)c + f->off;
    char buf[AMB_STR], *end;
    errno = 0;
    switch (f->type) {
    case T_STR:
        return parse_string(v, base, f->size);
    case T_INT: {
        long x = strtol(v, &end, 10);
        if (errno || *end || end == v)
            return -1;
        *(int *)base = (int)x;
        return 0;
    }
    case T_DBL: {
        double x = strtod(v, &end);
        if (errno || *end || end == v)
            return -1;
        *(double *)base = x;
        return 0;
    }
    case T_BOOL:
        if (!strcmp(v, "true"))
            *(int *)base = 1;
        else if (!strcmp(v, "false"))
            *(int *)base = 0;
        else
            return -1;
        return 0;
    case T_CORNER: {
        static const char *names[] = {"bottom-left", "top-left", "top-right", "bottom-right"};
        if (parse_string(v, buf, sizeof(buf)))
            return -1;
        for (int i = 0; i < 4; i++)
            if (!strcmp(buf, names[i])) {
                *(enum amb_corner *)base = (enum amb_corner)i;
                return 0;
            }
        return -1;
    }
    case T_DIR:
        if (parse_string(v, buf, sizeof(buf)))
            return -1;
        if (!strcmp(buf, "cw"))
            *(int *)base = 1;
        else if (!strcmp(buf, "ccw"))
            *(int *)base = 0;
        else
            return -1;
        return 0;
    }
    return -1;
}

int config_load(amb_config *c, const char *path, char *err, size_t errlen)
{
    FILE *fp = fopen(path, "r");
    if (!fp) {
        snprintf(err, errlen, "%s: %s", path, strerror(errno));
        return -1;
    }
    char line[512], section[32] = "";
    int lineno = 0, rc = 0;
    while (fgets(line, sizeof(line), fp)) {
        lineno++;
        strip_comment(line);
        char *s = trim(line);
        if (!*s)
            continue;
        if (*s == '[') {
            char *e = strchr(s, ']');
            if (!e || e[1]) {
                snprintf(err, errlen, "%s:%d: invalid section", path, lineno);
                rc = -1;
                break;
            }
            *e = 0;
            snprintf(section, sizeof(section), "%s", trim(s + 1));
            continue;
        }
        char *eq = strchr(s, '=');
        if (!eq) {
            snprintf(err, errlen, "%s:%d: expected 'key = value'", path, lineno);
            rc = -1;
            break;
        }
        *eq = 0;
        char *key = trim(s), *val = trim(eq + 1);
        /* [strip2]..[strip4]: same keys, routed into the strip array */
        if (!strncmp(section, "strip", 5) && section[5] >= '2' && section[5] <= '9') {
            int idx = atoi(section + 5);
            if (idx >= 2 && idx <= AMB_MAX_STRIPS) {
                for (size_t i = 0; i < sizeof(strip_fields) / sizeof(strip_fields[0]); i++) {
                    if (strcmp(strip_fields[i].key, key))
                        continue;
                    field f2 = {.section = "", .key = key, .type = strip_fields[i].type,
                                .off = offsetof(amb_config, strip) +
                                       (size_t)(idx - 1) * sizeof(amb_strip) + strip_fields[i].off,
                                .size = strip_fields[i].size};
                    if (set_field(c, &f2, val)) {
                        snprintf(err, errlen, "%s:%d: invalid value for [%s] %s: %s", path,
                                 lineno, section, key, val);
                        rc = -1;
                        goto out;
                    }
                    c->strip[idx - 1].enabled = 1;
                    if (idx > c->strip_count)
                        c->strip_count = idx;
                    key = NULL;
                    break;
                }
                if (key)
                    log_msg(LOG_WARN, "%s:%d: unknown key [%s] %s ignored", path, lineno,
                            section, key);
                continue;
            }
        }
        const field *f = NULL;
        for (size_t i = 0; i < sizeof(fields) / sizeof(fields[0]); i++)
            if (!strcmp(fields[i].section, section) && !strcmp(fields[i].key, key))
                f = &fields[i];
        if (!f) {
            log_msg(LOG_WARN, "%s:%d: unknown key [%s] %s ignored", path, lineno,
                    section, key);
            continue;
        }
        if (set_field(c, f, val)) {
            snprintf(err, errlen, "%s:%d: invalid value for [%s] %s: %s", path, lineno, section,
                     key, val);
            rc = -1;
            break;
        }
    }
out:
    fclose(fp);
    return rc;
}

/* Builds the effective configuration of strip i: strip 0 is the flat config,
   strips 1.. take their per-strip overrides from [strip2]..[strip4]. */
void config_strip_view(const amb_config *c, int i, amb_config *out)
{
    *out = *c;
    if (i <= 0 || i >= AMB_MAX_STRIPS || !c->strip[i].enabled)
        return;
    const amb_strip *s = &c->strip[i];
    snprintf(out->host, sizeof(out->host), "%s", s->host);
    out->port = s->port;
    out->offset = s->offset;
    out->destination_id = s->destination_id;
    out->rate_hz = s->rate_hz;
    out->left = s->left; out->top = s->top; out->right = s->right; out->bottom = s->bottom;
    out->corner_zones = s->corner_zones;
    snprintf(out->topology_mode, sizeof(out->topology_mode), "%s", s->topology_mode);
    out->columns = s->columns;
    snprintf(out->region, sizeof(out->region), "%s", s->region);
    out->start = s->start;
    out->clockwise = s->clockwise;
    out->leds_per_zone = s->leds_per_zone;
    out->scale_width = s->scale_width;
    out->scale_height = s->scale_height;
    out->depth = s->depth;
    out->gamma = s->gamma;
    snprintf(out->gamma_mode, sizeof(out->gamma_mode), "%s", s->gamma_mode);
    out->gamma_linear = s->gamma_linear;
    out->brightness = s->brightness;
    out->saturation = s->saturation;
    out->smoothing_ms = s->smoothing_ms;
    out->black_threshold = s->black_threshold;
    out->black_frames = s->black_frames;
    out->pad = s->pad;
    out->tail = s->tail;
    out->extend = s->extend;
    out->fade = s->fade;
}

#define CHECK(cond, ...)                                                                           \
    do {                                                                                           \
        if (!(cond)) {                                                                             \
            snprintf(err, errlen, __VA_ARGS__);                                                    \
            return -1;                                                                             \
        }                                                                                          \
    } while (0)

int config_validate(const amb_config *c, char *err, size_t errlen)
{
    CHECK(c->fps > 0 && c->fps <= 60, "agent.fps must be in (0, 60]");
    CHECK(c->idle_fps > 0 && c->idle_fps <= c->fps, "agent.idle_fps must be in (0, fps]");
    CHECK(c->width >= 16 && c->height >= 16, "capture.width/height too small");
    CHECK(c->jpeg_quality >= 1 && c->jpeg_quality <= 100, "capture.jpeg_quality outside 1..100");
    CHECK(c->backoff_min_ms > 0 && c->backoff_max_ms >= c->backoff_min_ms,
          "capture.backoff_* invalid");
    CHECK(c->left >= 0 && c->top >= 0 && c->right >= 0 && c->bottom >= 0 && c->corner_zones >= 0,
          "topology: negative zone count");
    int zones = config_zone_count(c);
    CHECK(zones > 0 && zones <= 480, "topology: %d zones (allowed 1..480)", zones);
    CHECK(c->leds_per_zone >= 1, "topology.leds_per_zone >= 1");
    CHECK(zones * c->leds_per_zone * 3 <= 1440,
          "topology: %d LEDs do not fit in one DDP packet (max. 480)", zones * c->leds_per_zone);
    CHECK(c->scale_width >= 8 && c->scale_height >= 8 && c->scale_width <= c->width &&
              c->scale_height <= c->height,
          "topology.scale_width/height invalid");
    CHECK(c->depth > 0 && c->depth <= 0.5, "topology.depth must be in (0, 0.5]");
    CHECK(!strcmp(c->topology_mode, "sides") || !strcmp(c->topology_mode, "average") ||
              !strcmp(c->topology_mode, "columns"),
          "topology.mode must be \"sides\", \"average\" or \"columns\"");
    if (!strcmp(c->topology_mode, "columns"))
        CHECK(c->columns >= 1 && c->columns <= 480, "topology.columns must be 1..480");
    CHECK(c->gamma >= 0.1 && c->gamma <= 5, "color.gamma outside 0.1..5");
    CHECK(!strcmp(c->gamma_mode, "power") || !strcmp(c->gamma_mode, "hybrid"),
          "color.gamma_mode must be \"power\" or \"hybrid\"");
    CHECK(c->gamma_linear >= 0 && c->gamma_linear <= 1,
          "color.gamma_linear outside 0..1 (hybrid only)");
    CHECK(c->brightness >= 0 && c->brightness <= 3, "color.brightness outside 0..3");
    CHECK(c->saturation >= 0 && c->saturation <= 3, "color.saturation outside 0..3");
    CHECK(c->smoothing_ms >= 0 && c->smoothing_ms <= 5000,
          "color.smoothing_ms must be in [0, 5000]");
    CHECK(c->black_frames >= 1, "color.black_frames >= 1");
    CHECK(!strcmp(c->driver, "ddp") || !strcmp(c->driver, "mock"),
          "output.driver must be \"ddp\" or \"mock\"");
    CHECK(c->port > 0 && c->port < 65536, "output.port invalid");
    CHECK(c->ctl_port >= 0 && c->ctl_port < 65536, "control.port invalid");
    CHECK(c->offset >= 0, "output.offset invalid");
    CHECK(c->rate_hz >= c->fps && c->rate_hz <= 200,
          "output.rate_hz must be in [agent.fps, 200]");
    CHECK(c->destination_id >= 0 && c->destination_id <= 255, "output.destination_id 0..255");
#ifdef HOST
    CHECK(!strcmp(c->method, "file"),
          "host build supports capture.method = \"file\" or \"shared\"");
#else
    CHECK(!strcmp(c->method, "busctl") || !strcmp(c->method, "gdbus"),
          "capture.method must be \"busctl\" or \"gdbus\"");
#endif
    return 0;
}
