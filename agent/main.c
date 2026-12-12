/* Ambilight agent: capture → 96×54 → zones → color → sender thread (DDP/mock). */
#include "capture.h"
#include "config.h"
#include "ctl.h"
#include "image.h"
#include "log.h"
#include "output.h"
#include "sender.h"
#include "httpctl.h"
#include "timeutil.h"
#include "zones.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

/* One strip pipeline: own config view, layout, colour state, sender and output. */
typedef struct {
    amb_config cfg;
    amb_layout layout;
    amb_color color;
    amb_sender sender;
    amb_output out;
    int zones;
    int average_mode, columns_mode;
    double rx0, ry0, rx1, ry1;
    double *raw, *target;
    uint8_t *zcol;
} pipeline;

#ifdef HOST
#define DEFAULT_CONFIG "config.toml"
#else
#define DEFAULT_CONFIG "/opt/ambilight/config.toml"
#endif

#ifndef AMB_VERSION
#define AMB_VERSION "dev"
#endif

static volatile sig_atomic_t running = 1;

static void on_signal(int sig)
{
    (void)sig;
    running = 0;
}

typedef struct {
    unsigned long frames, failures_total, black_frames;
    double cap_sum, cap_max, proc_sum;
    double t_start;
    double cpu_start; /* CPU seconds (incl. gdbus child processes) */
} stats_t;

static double cpu_seconds(void)
{
    struct rusage self, kids;
    getrusage(RUSAGE_SELF, &self);
    getrusage(RUSAGE_CHILDREN, &kids);
    return self.ru_utime.tv_sec + self.ru_stime.tv_sec + kids.ru_utime.tv_sec +
           kids.ru_stime.tv_sec +
           (self.ru_utime.tv_usec + self.ru_stime.tv_usec + kids.ru_utime.tv_usec +
            kids.ru_stime.tv_usec) /
               1e6;
}

static void stats_reset(stats_t *s)
{
    memset(s, 0, sizeof(*s));
    s->t_start = now_ms();
    s->cpu_start = cpu_seconds();
}

static void mkdir_parent(const char *path)
{
    char dir[AMB_STR];
    snprintf(dir, sizeof(dir), "%s", path);
    char *slash = strrchr(dir, '/');
    if (slash && slash != dir) {
        *slash = 0;
        mkdir(dir, 0755);
    }
}

/* Writes the health status atomically (tmp + rename) and logs the stats. */
static void report(const amb_config *c, stats_t *s, const amb_output *o, amb_sender *snd,
                   const char *state, int failures)
{
    amb_sender_stats ss = {0, 0, 0, 0};
    if (snd)
        sender_take_stats(snd, &ss);
    double el = (now_ms() - s->t_start) / 1000.0;
    double fps = el > 0 ? s->frames / el : 0;
    double out_hz = el > 0 ? ss.sends / el : 0;
    double cpu = el > 1 ? 100.0 * (cpu_seconds() - s->cpu_start) / el : 0;
    double cap = s->frames ? s->cap_sum / s->frames : 0;
    double proc = s->frames ? s->proc_sum / s->frames : 0;
    log_msg(LOG_INFO,
            "stats state=%s fps=%.1f out_hz=%.1f capture_ms=%.0f/%.0f process_ms=%.1f "
            "latency_ms=%.0f/%.0f cpu=%.0f%% black=%lu failures=%lu sent=%lu send_errors=%lu",
            state, fps, out_hz, cap, s->cap_max, proc, ss.latency_avg, ss.latency_max, cpu,
            s->black_frames, s->failures_total, o->sent, o->errors);
    if (c->status_file[0]) {
        char tmp[AMB_STR + 8];
        snprintf(tmp, sizeof(tmp), "%s.tmp", c->status_file);
        mkdir_parent(c->status_file);
        FILE *fp = fopen(tmp, "w");
        if (fp) {
            fprintf(fp,
                    "time=%ld\nstate=%s\npid=%d\nfps=%.1f\nout_hz=%.1f\ncapture_ms=%.0f\n"
                    "latency_ms=%.0f\nlatency_max_ms=%.0f\ncpu_percent=%.0f\n"
                    "consecutive_failures=%d\nsent=%lu\nsend_errors=%lu\nversion=%s\n",
                    (long)time(NULL), state, (int)getpid(), fps, out_hz, cap, ss.latency_avg,
                    ss.latency_max, cpu, failures, o->sent, o->errors, AMB_VERSION);
            if (fclose(fp) == 0)
                rename(tmp, c->status_file);
        }
    }
    stats_reset(s);
}

static void sleep_ms(double ms)
{
    if (ms <= 0)
        return;
    struct timespec ts = {(time_t)(ms / 1000), (long)((ms - (long)(ms / 1000) * 1000) * 1e6)};
    while (nanosleep(&ts, &ts) && errno == EINTR && running)
        ;
}

static void send_black(amb_output *o, int leds)
{
    uint8_t buf[DDP_MAX_DATA] = {0};
    o->send(o, buf, leds);
}

/* Draws the zone rectangles in their output color into the image (preview). */
static void render_preview(const amb_image *img, const amb_layout *l, const uint8_t *colors,
                           const char *path)
{
    amb_image p = {img->w, img->h, malloc((size_t)img->w * img->h * 3)};
    if (!p.px)
        return;
    memcpy(p.px, img->px, (size_t)img->w * img->h * 3);
    for (int z = 0; z < l->count; z++) {
        const amb_rect *r = &l->rects[z];
        for (int y = r->y0; y < r->y1; y++)
            for (int x = r->x0; x < r->x1; x++)
                memcpy(p.px + ((size_t)y * p.w + x) * 3, colors + z * 3, 3);
    }
    image_write_ppm(&p, path);
    free(p.px);
}

static int daemonize(void)
{
    pid_t pid = fork();
    if (pid < 0)
        return -1;
    if (pid > 0) {
        printf("started (pid %d)\n", (int)pid);
        fflush(stdout);
        _exit(0);
    }
    setsid();
    int fd = open("/dev/null", O_RDWR);
    if (fd >= 0) {
        dup2(fd, STDIN_FILENO);
        dup2(fd, STDOUT_FILENO);
        if (fd > 2)
            close(fd);
    }
    return 0;
}

static void usage(void)
{
    fprintf(stderr,
            "ambilight-agent %s\n"
            "Usage: ambilight-agent [COMMAND] [-c config.toml] [-n N] [-v]\n"
            "Commands:\n"
            "  run             run in the foreground (default), log to stderr\n"
            "  start           start as daemon (idempotent), log to agent.log_file\n"
            "  stop            stop the running agent (LEDs off)\n"
            "  restart         stop + start\n"
            "  status          show process and last status (exit 3 = not running)\n"
            "  health          health check (exit 0 = healthy)\n"
            "  check           validate the configuration only\n"
            "  snapshot DIR    capture one frame, write PPMs (frame, scaled, zones) to DIR\n"
            "Options:\n"
            "  -c PATH         configuration (default: %s)\n"
            "  -n N            exit after N frames\n"
            "  -v              debug log\n",
            AMB_VERSION, DEFAULT_CONFIG);
}

int main(int argc, char **argv)
{
    const char *cfg_path = DEFAULT_CONFIG, *snapshot = NULL, *cmd = "run";
    long max_frames = 0;
    int verbose = 0;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        const char *next = i + 1 < argc ? argv[i + 1] : NULL;
        if (!strcmp(a, "-c") && next)
            cfg_path = argv[++i];
        else if (!strcmp(a, "-n") && next)
            max_frames = strtol(argv[++i], NULL, 10);
        else if (!strcmp(a, "-v"))
            verbose = 1;
        else if (!strcmp(a, "--version") || !strcmp(a, "version")) {
            printf("ambilight-agent %s\n", AMB_VERSION);
            return 0;
        } else if (!strcmp(a, "snapshot") && next) {
            cmd = a;
            snapshot = argv[++i];
        } else if (!strcmp(a, "run") || !strcmp(a, "start") || !strcmp(a, "stop") ||
                   !strcmp(a, "restart") || !strcmp(a, "status") || !strcmp(a, "health") ||
                   !strcmp(a, "check"))
            cmd = a;
        else {
            usage();
            return 2;
        }
    }

    amb_config cfg;
    char err[256];
    config_defaults(&cfg);
    if (config_load(&cfg, cfg_path, err, sizeof(err)) || config_validate(&cfg, err, sizeof(err))) {
        log_msg(LOG_ERROR, "config: %s", err);
        return 1;
    }
    log_set_level(verbose ? "debug" : cfg.log_level);
    int zones = config_zone_count(&cfg);
    int leds = zones * cfg.leds_per_zone;

    if (!strcmp(cmd, "check")) {
        printf("ok: %d zones, %d LEDs, capture %s, target %s %s:%d\n", zones, leds, cfg.method,
               cfg.driver, cfg.host, cfg.port);
        return 0;
    }
    if (!strcmp(cmd, "stop"))
        return ctl_stop(&cfg);
    if (!strcmp(cmd, "status"))
        return ctl_status(&cfg);
    if (!strcmp(cmd, "health"))
        return ctl_health(&cfg);

    const char *logfile = NULL;
    int daemon = 0;
    if (!strcmp(cmd, "restart")) {
        ctl_stop(&cfg);
        cmd = "start";
    }
    if (!strcmp(cmd, "start")) {
        pid_t pid = ctl_running(&cfg);
        if (pid) {
            printf("already running (pid %d)\n", (int)pid);
            return 0;
        }
        logfile = cfg.log_file;
        daemon = 1;
    } else if (!strcmp(cmd, "run")) {
        pid_t pid = ctl_running(&cfg);
        if (pid) {
            fprintf(stderr, "agent already running as daemon (pid %d)\n", (int)pid);
            return 1;
        }
    }

    if (logfile) {
        mkdir_parent(logfile);
        if (!freopen(logfile, "a", stderr)) {
            fprintf(stdout, "log %s not writable: %s\n", logfile, strerror(errno));
            return 1;
        }
    }
    if (daemon && daemonize()) {
        log_msg(LOG_ERROR, "daemonize failed: %s", strerror(errno));
        return 1;
    }
    if (!snapshot && ctl_write_pid(&cfg))
        log_msg(LOG_WARN, "pid file %s not writable", cfg.pid_file);

    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = on_signal;
    sigaction(SIGTERM, &sa, NULL);
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGHUP, &sa, NULL);
    signal(SIGPIPE, SIG_IGN);

    amb_capture cap;
    amb_image scaled = {cfg.scale_width, cfg.scale_height,
                        malloc((size_t)cfg.scale_width * cfg.scale_height * 3)};
    int nstrips = cfg.strip_count;
    pipeline *pl = calloc((size_t)nstrips, sizeof(pipeline));
    if (!scaled.px || !pl || capture_open(&cap, &cfg)) {
        log_msg(LOG_ERROR, "initialization failed");
        return 1;
    }
    for (int i = 0; i < nstrips; i++) {
        pipeline *p = &pl[i];
        config_strip_view(&cfg, i, &p->cfg);
        p->zones = config_zone_count(&p->cfg);
        p->average_mode = !strcmp(p->cfg.topology_mode, "average");
        p->columns_mode = !strcmp(p->cfg.topology_mode, "columns");
        p->rx0 = 0; p->ry0 = 0; p->rx1 = 1; p->ry1 = 1;
        if (p->average_mode && p->cfg.region[0]) {
            double a, b, w2, h2;
            if (sscanf(p->cfg.region, "%lf,%lf,%lf,%lf", &a, &b, &w2, &h2) == 4) {
                p->rx0 = a; p->ry0 = b; p->rx1 = a + w2; p->ry1 = b + h2;
            } else {
                log_msg(LOG_WARN, "strip %d: topology.region needs \"x,y,w,h\", using whole image", i + 1);
            }
        }
        p->raw = malloc(sizeof(double) * p->zones * 3);
        p->target = malloc(sizeof(double) * p->zones * 3);
        p->zcol = malloc((size_t)p->zones * 3);
        if (!p->raw || !p->target || !p->zcol || output_open(&p->out, &p->cfg) ||
            (!p->average_mode && !p->columns_mode &&
             layout_build(&p->cfg, scaled.w, scaled.h, &p->layout)) ||
            color_init(&p->color, &p->cfg, p->zones)) {
            log_msg(LOG_ERROR, "strip %d: initialization failed", i + 1);
            return 1;
        }
        if (!snapshot && sender_start(&p->sender, &p->color, &p->out, p->zones,
                                      p->cfg.leds_per_zone, p->cfg.pad, p->cfg.tail, p->cfg.extend, p->cfg.fade,
                                      p->cfg.rate_hz)) {
            log_msg(LOG_ERROR, "strip %d: cannot start sender thread", i + 1);
            return 1;
        }
        log_msg(LOG_INFO,
                "ambilight-agent %s: strip %d/%d: %d zones × %d LEDs → %s %s:%d, %.0f Hz, "
                "smoothing %.0f ms",
                AMB_VERSION, i + 1, nstrips, p->zones, p->cfg.leds_per_zone, p->cfg.driver,
                p->cfg.host, p->cfg.port, p->cfg.rate_hz, p->cfg.smoothing_ms);
    }
    if (!snapshot) {
        amb_sender *senders[AMB_MAX_STRIPS];
        for (int i = 0; i < nstrips; i++)
            senders[i] = &pl[i].sender;
        httpctl_start(&cfg, senders, nstrips);
    }

    const double period = 1000.0 / cfg.fps, idle_period = 1000.0 / cfg.idle_fps;
    double black_since = 0;
    stats_t st;
    stats_reset(&st);
    if (!snapshot)
        report(&cfg, &st, &pl[0].out, &pl[0].sender, "starting", 0);
    double next_report = now_ms() + cfg.stats_interval_s * 1000.0;
    int failures = 0, standby = 0, backoff = cfg.backoff_min_ms, exit_code = 0;
    long frames = 0;

    while (running) {
        double t0 = now_ms();
        amb_image frame = {0, 0, NULL};
        int rc = capture_frame(&cap, &frame);
        double t_cap = now_ms();

        if (rc != CAP_OK) {
            failures++;
            st.failures_total++;
            if (failures <= 3 || failures % 50 == 0) {
                char detail[32] = "";
                if (rc == CAP_ERR_RET)
                    snprintf(detail, sizeof(detail), " (ret=%d)", cap.last_ret);
                log_msg(LOG_WARN, "capture error #%d: %s%s, retrying in %d ms", failures,
                        capture_strerror(rc), detail, backoff);
            }
            if (!standby && failures >= cfg.standby_after_failures) {
                standby = 1;
                log_msg(LOG_INFO, "no frames (standby?) → LEDs off, agents paused");
                if (!snapshot)
                    for (int i = 0; i < nstrips; i++)
                        sender_pause(&pl[i].sender);
            }
            if (snapshot) {
                exit_code = 1;
                break;
            }
            sleep_ms(backoff);
            backoff = backoff * 2 > cfg.backoff_max_ms ? cfg.backoff_max_ms : backoff * 2;
        } else {
            if (standby)
                log_msg(LOG_INFO, "frames available again after %d failures", failures);
            standby = 0;
            failures = 0;
            backoff = cfg.backoff_min_ms;

            image_downscale(&frame, &scaled);
            double luma = image_mean_luma(&scaled);
            int black = 0;
            for (int i = 0; i < nstrips; i++) {
                pipeline *p = &pl[i];
                if (p->average_mode)
                    image_mean_rect(&scaled, p->rx0, p->ry0, p->rx1, p->ry1, p->raw);
                else if (p->columns_mode)
                    zones_sample_columns(&scaled, p->zones, p->raw);
                else
                    zones_sample(&p->layout, &scaled, p->raw);
                int b = color_target(&p->color, p->raw, luma, p->target);
                if (i == 0)
                    black = b;
                if (!snapshot && !httpctl_hold(i))
                    sender_update(&p->sender, p->target, t0);
            }
            double t_proc = now_ms();

            st.frames++;
            st.black_frames += black;
            st.cap_sum += t_cap - t0;
            st.cap_max = t_cap - t0 > st.cap_max ? t_cap - t0 : st.cap_max;
            st.proc_sum += t_proc - t_cap;
            log_msg(LOG_DEBUG, "frame %ldx%d capture=%.0fms decode=%.1fms process=%.1fms",
                    (long)frame.w, frame.h, t_cap - t0, cap.decode_ms, t_proc - t_cap);

            if (snapshot) {
                pipeline *p0 = &pl[0];
                color_smooth(&p0->color, p0->target, 0, p0->zcol);
                char pth[AMB_STR + 32];
                snprintf(pth, sizeof(pth), "%s/frame.ppm", snapshot);
                image_write_ppm(&frame, pth);
                snprintf(pth, sizeof(pth), "%s/scaled.ppm", snapshot);
                image_write_ppm(&scaled, pth);
                snprintf(pth, sizeof(pth), "%s/zones.ppm", snapshot);
                if (!p0->average_mode && !p0->columns_mode)
                    render_preview(&scaled, &p0->layout, p0->zcol, pth);
                printf("snapshot: frame %dx%d, capture %.0f ms (decode %.1f ms), "
                       "process %.1f ms, mean_luma %.1f\n",
                       frame.w, frame.h, t_cap - t0, cap.decode_ms, t_proc - t_cap, luma);
                for (int z = 0; z < p0->zones; z++)
                    printf("zone %2d: %3d %3d %3d\n", z, p0->zcol[z * 3], p0->zcol[z * 3 + 1],
                           p0->zcol[z * 3 + 2]);
                image_free(&frame);
                break;
            }
            image_free(&frame);
            if (max_frames && ++frames >= max_frames)
                break;
            if (!black)
                black_since = 0;
            else if (!black_since)
                black_since = t0;
            int idle = black_since && t0 - black_since >= cfg.idle_after_s * 1000.0;
            sleep_ms(t0 + (idle ? idle_period : period) - now_ms());
        }

        if (now_ms() >= next_report) {
            report(&cfg, &st, &pl[0].out, &pl[0].sender, standby ? "standby" : "running", failures);
            next_report = now_ms() + cfg.stats_interval_s * 1000.0;
            if (logfile && cfg.log_max_kb > 0 && ftell(stderr) > cfg.log_max_kb * 1024L &&
                freopen(logfile, "w", stderr))
                log_msg(LOG_INFO, "log cleared (> %d KB)", cfg.log_max_kb);
        }
    }

    if (!snapshot) {
        for (int i = 0; i < nstrips; i++) {
            sender_stop(&pl[i].sender);
            send_black(&pl[i].out, pl[i].cfg.pad + pl[i].zones * pl[i].cfg.leds_per_zone + pl[i].cfg.tail);
            pl[i].out.close(&pl[i].out);
            layout_free(&pl[i].layout);
            color_free(&pl[i].color);
            free(pl[i].raw);
            free(pl[i].target);
            free(pl[i].zcol);
        }
        report(&cfg, &st, &pl[0].out, NULL, "stopped", failures);
    }
    log_msg(LOG_INFO, "exited");
    capture_close(&cap);
    free(scaled.px);
    free(pl);
    if (!snapshot)
        unlink(cfg.pid_file);
    return exit_code;
}
