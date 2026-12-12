#include "sender.h"
#include "timeutil.h"

#include <stdlib.h>
#include <math.h>
#include <string.h>
#include <sys/time.h>

#define KEEPALIVE_MS 1000.0 /* on a still image: packets keep WLED in realtime mode */
#define CONVERGED 0.5       /* deviation (0..255) below which nothing is left to blend */

/* Waits until monotonic time deadline_ms or until signalled (mu held). */
static void wait_until(amb_sender *s, double deadline_ms)
{
    double left = deadline_ms - now_ms();
    if (left <= 0)
        return;
    /* pthread_cond_timedwait expects wall-clock time; macOS has no condattr_setclock. */
    struct timeval tv;
    gettimeofday(&tv, NULL);
    double abs_ms = tv.tv_sec * 1000.0 + tv.tv_usec / 1000.0 + left;
    struct timespec ts;
    ts.tv_sec = (time_t)(abs_ms / 1000.0);
    ts.tv_nsec = (long)((abs_ms - (double)ts.tv_sec * 1000.0) * 1e6);
    if (ts.tv_nsec >= 1000000000L) {
        ts.tv_sec++;
        ts.tv_nsec -= 1000000000L;
    }
    pthread_cond_timedwait(&s->cv, &s->mu, &ts);
}

static void send_pixels(amb_sender *s, const uint8_t *zcol)
{
    uint8_t leds[DDP_MAX_DATA];
    int n = s->zones * s->per_zone;
    memset(leds, 0, (size_t)(s->pad + s->tail) * 3);
    for (int z = 0; z < s->zones; z++)
        for (int i = 0; i < s->per_zone; i++)
            memcpy(leds + (s->pad + z * s->per_zone + i) * 3, zcol + z * 3, 3);
    if (s->extend > 0 && s->zones > 0) {
        /* Repeat the edge colours into the margins, `extend` LEDs per side,
           starting at the LED next to the zone (so the far rest stays dark). */
        int ep = s->extend < s->pad ? s->extend : s->pad;
        int et = s->extend < s->tail ? s->extend : s->tail;
        for (int i = 0; i < ep; i++) {
            double x = (double)i / (double)(ep + 1);
            double f = s->fade ? pow(1.0 - x, 1.6) : 1.0;
            uint8_t *d = leds + (s->pad - 1 - i) * 3;
            for (int k = 0; k < 3; k++)
                d[k] = (uint8_t)(zcol[k] * f);
        }
        for (int i = 0; i < et; i++) {
            double x = (double)i / (double)(et + 1);
            double f = s->fade ? pow(1.0 - x, 1.6) : 1.0;
            uint8_t *d = leds + (s->pad + n + i) * 3;
            const uint8_t *src = zcol + (s->zones - 1) * 3;
            for (int k = 0; k < 3; k++)
                d[k] = (uint8_t)(src[k] * f);
        }
    }
    s->out->send(s->out, leds, s->pad + n + s->tail);
}

static void *run(void *arg)
{
    amb_sender *s = arg;
    double *target = malloc(sizeof(double) * s->zones * 3);
    uint8_t *zcol = malloc((size_t)s->zones * 3);
    double last_step = now_ms(), last_send = 0, next_tick = now_ms();

    pthread_mutex_lock(&s->mu);
    while (!s->stop) {
        int active = s->have_target && !s->paused;
        if (!s->new_target && !s->black_pending) {
            if (active)
                wait_until(s, next_tick);
            else
                pthread_cond_wait(&s->cv, &s->mu);
        }
        if (s->stop)
            break;

        if (s->black_pending) {
            s->black_pending = 0;
            pthread_mutex_unlock(&s->mu);
            memset(zcol, 0, (size_t)s->zones * 3);
            send_pixels(s, zcol);
            pthread_mutex_lock(&s->mu);
            s->sends++;
            continue;
        }
        double now = now_ms();
        if (!s->have_target || s->paused || (!s->new_target && now < next_tick))
            continue;

        int fresh = s->new_target;
        double t0 = s->target_t0;
        s->new_target = 0;
        if (s->reset) {
            color_reset(s->color);
            s->reset = 0;
        }
        memcpy(target, s->target, sizeof(double) * s->zones * 3);
        pthread_mutex_unlock(&s->mu);

        double diff = color_smooth(s->color, target, now - last_step, zcol);
        last_step = now;
        next_tick = now + s->period_ms;
        int sent = 0;
        if (fresh || diff > CONVERGED || now - last_send >= KEEPALIVE_MS) {
            send_pixels(s, zcol);
            last_send = now_ms();
            sent = 1;
        }

        pthread_mutex_lock(&s->mu);
        if (sent) {
            s->sends++;
            if (fresh) {
                double lat = last_send - t0;
                s->lat_sum += lat;
                s->lat_max = lat > s->lat_max ? lat : s->lat_max;
                s->lat_n++;
            }
        }
    }
    pthread_mutex_unlock(&s->mu);
    free(target);
    free(zcol);
    return NULL;
}

int sender_start(amb_sender *s, amb_color *color, amb_output *out, int zones, int per_zone,
                 int pad, int tail, int extend, int fade, double rate_hz)
{
    memset(s, 0, sizeof(*s));
    s->color = color;
    s->out = out;
    s->zones = zones;
    s->per_zone = per_zone;
    s->pad = pad;
    s->tail = tail;
    s->extend = extend;
    s->fade = fade;
    s->period_ms = 1000.0 / rate_hz;
    s->target = calloc((size_t)zones * 3, sizeof(double));
    if (!s->target)
        return -1;
    pthread_mutex_init(&s->mu, NULL);
    pthread_cond_init(&s->cv, NULL);
    if (pthread_create(&s->thread, NULL, run, s)) {
        free(s->target);
        return -1;
    }
    s->started = 1;
    return 0;
}

void sender_update(amb_sender *s, const double *target, double t0)
{
    pthread_mutex_lock(&s->mu);
    memcpy(s->target, target, sizeof(double) * s->zones * 3);
    s->target_t0 = t0;
    s->have_target = 1;
    s->new_target = 1;
    if (s->paused) {
        s->paused = 0;
        s->reset = 1; /* after standby, jump straight to the new image */
    }
    pthread_cond_signal(&s->cv);
    pthread_mutex_unlock(&s->mu);
}

void sender_pause(amb_sender *s)
{
    pthread_mutex_lock(&s->mu);
    s->paused = 1;
    s->black_pending = 1;
    pthread_cond_signal(&s->cv);
    pthread_mutex_unlock(&s->mu);
}

void sender_take_stats(amb_sender *s, amb_sender_stats *st)
{
    pthread_mutex_lock(&s->mu);
    st->sends = s->sends;
    st->latency_n = s->lat_n;
    st->latency_avg = s->lat_n ? s->lat_sum / s->lat_n : 0;
    st->latency_max = s->lat_max;
    s->sends = 0;
    s->lat_sum = s->lat_max = 0;
    s->lat_n = 0;
    pthread_mutex_unlock(&s->mu);
}

void sender_stop(amb_sender *s)
{
    if (!s->started)
        return;
    pthread_mutex_lock(&s->mu);
    s->stop = 1;
    pthread_cond_signal(&s->cv);
    pthread_mutex_unlock(&s->mu);
    pthread_join(s->thread, NULL);
    pthread_mutex_destroy(&s->mu);
    pthread_cond_destroy(&s->cv);
    free(s->target);
    s->started = 0;
}
