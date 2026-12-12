/* Sender thread: outputs the zone colors at output.rate_hz, blending
 * time-based between the (slower) capture frames. */
#ifndef AMB_SENDER_H
#define AMB_SENDER_H

#include "output.h"
#include "zones.h"

#include <pthread.h>

typedef struct {
    pthread_mutex_t mu;
    pthread_cond_t cv;
    pthread_t thread;
    int started;

    amb_color *color; /* smoothing state, owned by the thread after start */
    amb_output *out;
    int zones, per_zone, pad, tail, extend, fade;
    double period_ms;

    /* protected by mu */
    double *target;    /* zones*3, target colors before gamma */
    double target_t0;  /* capture start of the frame target came from */
    int have_target, new_target, reset, paused, black_pending, stop;
    unsigned long sends;
    double lat_sum, lat_max;
    unsigned long lat_n;
} amb_sender;

typedef struct {
    unsigned long sends, latency_n;
    double latency_avg, latency_max; /* capture start → first send of the frame */
} amb_sender_stats;

int sender_start(amb_sender *s, amb_color *color, amb_output *out, int zones, int per_zone,
                 int pad, int tail, int extend, int fade, double rate_hz);
/* New target colors from a capture frame (t0 = capture start, for latency). */
void sender_update(amb_sender *s, const double *target, double t0);
/* LEDs black and stop sending (standby); sender_update resumes. */
void sender_pause(amb_sender *s);
/* Returns the stats since the last call and resets them. */
void sender_take_stats(amb_sender *s, amb_sender_stats *st);
/* Stops the thread; afterwards out belongs to the caller again. */
void sender_stop(amb_sender *s);

#endif
