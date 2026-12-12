/* Ambilight agent configuration (TOML subset, see config.toml). */
#ifndef AMB_CONFIG_H
#define AMB_CONFIG_H

#include <stddef.h>

#define AMB_STR 256
#define AMB_MAX_STRIPS 4

/* One output strip: everything that can differ between strips. The flat fields
   in amb_config describe strip 1 ([output]/[topology]/[color]); [strip2]..[strip4]
   override the same keys per strip. */
typedef struct {
    int enabled;
    char host[AMB_STR];
    int port, offset, destination_id;
    double rate_hz;
    int left, top, right, bottom, corner_zones;
    char topology_mode[16];
    int columns;
    char region[64];
    int start;
    int clockwise;
    int leds_per_zone, scale_width, scale_height;
    int pad;               /* pixels sent before the zones (strip area outside the TV) */
    int tail;              /* pixels sent after the zones */
    int extend;            /* pad/tail repeat the first/last zone colour, this many LEDs per side */
    int fade;              /* 1 = fade the extended colour out towards the strip ends */
    double depth;
    double gamma, brightness, saturation, smoothing_ms, black_threshold;
    char gamma_mode[16];
    double gamma_linear;
    int black_frames;
} amb_strip;

enum amb_corner { CORNER_BL = 0, CORNER_TL, CORNER_TR, CORNER_BR };

typedef struct {
    /* [agent] */
    double fps;
    double idle_fps;   /* rate during a sustained black image */
    int idle_after_s;  /* black-image duration before the idle rate */
    int stats_interval_s;
    char log_level[16];
    amb_strip strip[AMB_MAX_STRIPS]; /* strip[0] mirrors the flat fields below */
    int strip_count;
    int ctl_port;  /* HTTP control port (0 = disabled) */
    char ctl_bind[16];
    char ctl_token[64]; /* optional: required in the X-Amb-Token header */
    char status_file[AMB_STR];
    char pid_file[AMB_STR];
    char log_file[AMB_STR]; /* log in daemon mode (start) */
    int log_max_kb; /* log file is cleared when exceeded (only --log) */

    /* [capture] */
    char method[16]; /* "busctl" | "gdbus" (TV), "file" (host build) */
    char busctl[AMB_STR];
    char gdbus[AMB_STR];
    int width, height, jpeg_quality;
    char dir[AMB_STR];
    char file_name[64];
    int timeout_ms;
    int backoff_min_ms, backoff_max_ms;
    int standby_after_failures;
    char host_image[AMB_STR];
    char share_file[AMB_STR]; /* shared frame buffer (writer or reader) */ /* host build only: image or directory */

    /* [topology] */
    int left, top, right, bottom; /* zones per side */
    int corner_zones;             /* zones per corner (only between populated sides) */
    enum amb_corner start;
    int clockwise;
    int leds_per_zone;
    int scale_width, scale_height;
    double depth; /* sampling depth as a fraction of image width/height */
    char topology_mode[16]; /* "sides" (default), "average" or "columns" */
    int columns;            /* mode "columns": number of vertical slices */
    char region[64];        /* "x,y,w,h" as image fractions, for average */

    /* [color] */
    double gamma, brightness, saturation;
    char gamma_mode[16];   /* "power" (default) or "hybrid" */
    double gamma_linear;   /* hybrid: weight of the linear part, 0..1 */
    double smoothing_ms; /* smoothing time constant, 0 = off */
    double black_threshold; /* mean luma 0..255 */
    int black_frames;
    int pad;
    int tail;
    int extend;
    int fade;

    /* [output] */
    char driver[16]; /* "ddp" | "mock" */
    char host[64];
    int port;
    double rate_hz; /* send rate (blending between capture frames) */
    int destination_id;
    int offset; /* DDP pixel offset: lets a second strip share one controller */
} amb_config;

void config_defaults(amb_config *c);
/* Reads a TOML file; unknown keys produce a warning.
 * Returns 0 on success, otherwise -1 (error message in err). */
int config_load(amb_config *c, const char *path, char *err, size_t errlen);
/* Checks value ranges; returns 0 = valid. */
int config_validate(const amb_config *c, char *err, size_t errlen);
/* Effective configuration of strip i (0 = flat config, 1.. = [strip2]..). */
void config_strip_view(const amb_config *c, int i, amb_config *out);
int config_zone_count(const amb_config *c);

#endif
