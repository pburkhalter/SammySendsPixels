/* Zone topology, sampling and color processing (gamma, EMA, black image). */
#ifndef AMB_ZONES_H
#define AMB_ZONES_H

#include "config.h"
#include "image.h"

#include <stdint.h>

typedef struct {
    int x0, y0, x1, y1; /* sampling rectangle in the scaled image, [x0,x1)×[y0,y1) */
} amb_rect;

typedef struct {
    int count;
    amb_rect *rects; /* in strip order (zone 0 = first LED group) */
} amb_layout;

typedef struct {
    int count;
    double gamma, brightness, saturation, black_threshold;
    double smoothing_ms; /* EMA time constant, 0 = no smoothing */
    int black_frames;
    int dark_run;     /* consecutive dark frames */
    int initialized;  /* EMA state valid */
    double *state;    /* count*3, smoothed colors 0..255 (before gamma) */
    uint8_t lut[256]; /* gamma table */
} amb_color;

int layout_build(const amb_config *c, int img_w, int img_h, amb_layout *out);
void layout_free(amb_layout *l);

/* Mean per zone (RGB 0..255, unrounded) into out[count*3]. */
void zones_sample(const amb_layout *l, const amb_image *img, double *out);
/* Splits the whole image into `count` vertical slices (full height) and writes
   their mean RGB into out[count*3]. */
void zones_sample_columns(const amb_image *img, int count, double *out);
/* Mean RGB of a rectangle given as image fractions (0..1). */
void image_mean_rect(const amb_image *img, double fx0, double fy0, double fx1, double fy1,
                     double out[3]);
/* Mean luma (BT.601) of the image. */
double image_mean_luma(const amb_image *img);

int color_init(amb_color *cs, const amb_config *c, int count);
void color_free(amb_color *cs);
/* Target colors of a frame: saturation, brightness, black image (0..255, before gamma).
 * raw: zone means, luma: mean image luma, target: count*3.
 * Returns 1 if the image counts as black. */
int color_target(amb_color *cs, const double *raw, double luma, double *target);
/* Moves the smoothed colors towards target for dt_ms (EMA with time constant
 * smoothing_ms, independent of capture and send rate) and writes them
 * gamma-corrected to out (count*3 bytes). Without a valid state, target is
 * taken directly. Returns: largest remaining deviation (0..255). */
double color_smooth(amb_color *cs, const double *target, double dt_ms, uint8_t *out);
/* Discards the smoothing state; the next step jumps straight to the target. */
void color_reset(amb_color *cs);
/* Gamma curve for a value 0..255. */
uint8_t color_gamma(double v, double gamma);

#endif
