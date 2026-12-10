#include "zones.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

/* The ring is always built clockwise from the bottom-left corner:
 *   segment 0 left (bottom→top), 1 corner top-left, 2 top (left→right),
 *   3 corner top-right, 4 right (top→bottom), 5 corner bottom-right,
 *   6 bottom (right→left), 7 corner bottom-left.
 * Start corner and direction are then applied by rotation/reversal. */

static int corner_segment(enum amb_corner k)
{
    switch (k) {
    case CORNER_TL:
        return 1;
    case CORNER_TR:
        return 3;
    case CORNER_BR:
        return 5;
    case CORNER_BL:
    default:
        return 7;
    }
}

static int clampi(int v, int lo, int hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

static amb_rect mkrect(int x0, int y0, int x1, int y1, int w, int h)
{
    amb_rect r;
    r.x0 = clampi(x0, 0, w - 1);
    r.y0 = clampi(y0, 0, h - 1);
    r.x1 = clampi(x1, r.x0 + 1, w);
    r.y1 = clampi(y1, r.y0 + 1, h);
    return r;
}

int layout_build(const amb_config *c, int w, int h, amb_layout *out)
{
    const int sides[4] = {c->left, c->top, c->right, c->bottom};
    int corner[4]; /* zones in segments 1,3,5,7 (corner between side i and i+1) */
    for (int i = 0; i < 4; i++)
        corner[i] = (sides[i] > 0 && sides[(i + 1) % 4] > 0) ? c->corner_zones : 0;
    const int has_tl = corner[0] > 0, has_tr = corner[1] > 0, has_br = corner[2] > 0,
              has_bl = corner[3] > 0;

    int n = config_zone_count(c);
    amb_rect *ring = calloc((size_t)n, sizeof(*ring));
    out->rects = calloc((size_t)n, sizeof(*out->rects));
    if (!ring || !out->rects) {
        free(ring);
        free(out->rects);
        return -1;
    }
    out->count = n;

    int dx = (int)lround(c->depth * w), dy = (int)lround(c->depth * h);
    dx = clampi(dx, 1, w);
    dy = clampi(dy, 1, h);

    int seg_start[8], idx = 0;
    for (int seg = 0; seg < 8; seg++) {
        seg_start[seg] = idx;
        if (seg % 2) { /* corner */
            int k = seg / 2, cnt = corner[k];
            amb_rect r;
            if (k == 0)
                r = mkrect(0, 0, dx, dy, w, h);
            else if (k == 1)
                r = mkrect(w - dx, 0, w, dy, w, h);
            else if (k == 2)
                r = mkrect(w - dx, h - dy, w, h, w, h);
            else
                r = mkrect(0, h - dy, dx, h, w, h);
            for (int i = 0; i < cnt; i++)
                ring[idx++] = r;
            continue;
        }
        int side = seg / 2, cnt = sides[side];
        for (int i = 0; i < cnt; i++) {
            amb_rect r;
            if (side == 0) { /* left, bottom→top */
                int a = has_tl ? dy : 0, b = has_bl ? h - dy : h;
                r = mkrect(0, b - (b - a) * (i + 1) / cnt, dx, b - (b - a) * i / cnt, w, h);
            } else if (side == 1) { /* top, left→right */
                int a = has_tl ? dx : 0, b = has_tr ? w - dx : w;
                r = mkrect(a + (b - a) * i / cnt, 0, a + (b - a) * (i + 1) / cnt, dy, w, h);
            } else if (side == 2) { /* right, top→bottom */
                int a = has_tr ? dy : 0, b = has_br ? h - dy : h;
                r = mkrect(w - dx, a + (b - a) * i / cnt, w, a + (b - a) * (i + 1) / cnt, w, h);
            } else { /* bottom, right→left */
                int a = has_bl ? dx : 0, b = has_br ? w - dx : w;
                r = mkrect(b - (b - a) * (i + 1) / cnt, h - dy, b - (b - a) * i / cnt, h, w, h);
            }
            ring[idx++] = r;
        }
    }

    int cs = corner_segment(c->start);
    int corner_first = seg_start[cs];
    int corner_end = (cs == 7) ? n : seg_start[cs + 1];
    for (int i = 0; i < n; i++) {
        int j = c->clockwise ? (corner_end + i) % n : ((corner_first - 1 - i) % n + n) % n;
        out->rects[i] = ring[j];
    }
    free(ring);
    return 0;
}

void layout_free(amb_layout *l)
{
    free(l->rects);
    l->rects = NULL;
    l->count = 0;
}

void zones_sample(const amb_layout *l, const amb_image *img, double *out)
{
    for (int z = 0; z < l->count; z++) {
        const amb_rect *r = &l->rects[z];
        unsigned long acc[3] = {0, 0, 0};
        for (int y = r->y0; y < r->y1; y++) {
            const uint8_t *p = img->px + ((size_t)y * img->w + r->x0) * 3;
            for (int x = r->x0; x < r->x1; x++, p += 3) {
                acc[0] += p[0];
                acc[1] += p[1];
                acc[2] += p[2];
            }
        }
        double cnt = (double)(r->x1 - r->x0) * (r->y1 - r->y0);
        for (int k = 0; k < 3; k++)
            out[z * 3 + k] = acc[k] / cnt;
    }
}

void zones_sample_columns(const amb_image *img, int count, double *out)
{
    for (int i = 0; i < count; i++) {
        int x0 = (int)((long)i * img->w / count);
        int x1 = (int)((long)(i + 1) * img->w / count);
        if (x1 <= x0)
            x1 = x0 + 1;
        double acc[3] = {0, 0, 0};
        long cnt = 0;
        for (int y = 0; y < img->h; y++)
            for (int x = x0; x < x1 && x < img->w; x++) {
                const uint8_t *p = img->px + ((size_t)y * img->w + x) * 3;
                acc[0] += p[0]; acc[1] += p[1]; acc[2] += p[2];
                cnt++;
            }
        for (int k = 0; k < 3; k++)
            out[i * 3 + k] = cnt ? acc[k] / (double)cnt : 0.0;
    }
}

void image_mean_rect(const amb_image *img, double fx0, double fy0, double fx1, double fy1,
                     double out[3])
{
    int x0 = (int)(fx0 * img->w), x1 = (int)(fx1 * img->w);
    int y0 = (int)(fy0 * img->h), y1 = (int)(fy1 * img->h);
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > img->w) x1 = img->w;
    if (y1 > img->h) y1 = img->h;
    double acc[3] = {0, 0, 0};
    long cnt = 0;
    for (int y = y0; y < y1; y++)
        for (int x = x0; x < x1; x++) {
            const uint8_t *p = img->px + ((size_t)y * img->w + x) * 3;
            acc[0] += p[0]; acc[1] += p[1]; acc[2] += p[2];
            cnt++;
        }
    for (int k = 0; k < 3; k++)
        out[k] = cnt ? acc[k] / (double)cnt : 0.0;
}

double image_mean_luma(const amb_image *img)
{
    size_t n = (size_t)img->w * img->h;
    unsigned long long acc = 0;
    for (size_t i = 0; i < n; i++) {
        const uint8_t *p = img->px + i * 3;
        acc += 299u * p[0] + 587u * p[1] + 114u * p[2];
    }
    return n ? (double)acc / 1000.0 / (double)n : 0.0;
}

uint8_t color_gamma(double v, double gamma)
{
    if (v <= 0)
        return 0;
    if (v >= 255)
        return 255;
    return (uint8_t)lround(255.0 * pow(v / 255.0, gamma));
}

int color_init(amb_color *cs, const amb_config *c, int count)
{
    memset(cs, 0, sizeof(*cs));
    cs->state = calloc((size_t)count * 3, sizeof(double));
    if (!cs->state)
        return -1;
    cs->count = count;
    cs->gamma = c->gamma;
    cs->brightness = c->brightness;
    cs->saturation = c->saturation;
    cs->smoothing_ms = c->smoothing_ms;
    cs->black_threshold = c->black_threshold;
    cs->black_frames = c->black_frames;
    for (int i = 0; i < 256; i++) {
        double x = i / 255.0;
        if (!strcmp(c->gamma_mode, "hybrid")) {
            /* Shadows linear (dark scenes stay visible), highlights on the
               power curve (no washing out). */
            double y = c->gamma_linear * x + (1.0 - c->gamma_linear) * pow(x, c->gamma);
            cs->lut[i] = (uint8_t)lround(255.0 * (y < 0 ? 0 : y > 1 ? 1 : y));
        } else {
            cs->lut[i] = color_gamma(i, c->gamma);
        }
    }
    return 0;
}

void color_free(amb_color *cs)
{
    free(cs->state);
    cs->state = NULL;
}

int color_target(amb_color *cs, const double *raw, double luma, double *target)
{
    cs->dark_run = luma < cs->black_threshold ? cs->dark_run + 1 : 0;
    int black = cs->dark_run >= cs->black_frames;
    for (int z = 0; z < cs->count; z++) {
        const double *p = raw + z * 3;
        double l = 0.299 * p[0] + 0.587 * p[1] + 0.114 * p[2];
        double v[3] = {0, 0, 0};
        if (!black) {
            for (int k = 0; k < 3; k++) {
                v[k] = (l + (p[k] - l) * cs->saturation) * cs->brightness;
                v[k] = v[k] < 0 ? 0 : v[k];
            }
            /* Hue-preserving soft clip: if the gain pushes a channel over 255,
               scale the whole zone down instead of clipping each channel
               separately (that would bleach the colour towards white). */
            double m = v[0] > v[1] ? v[0] : v[1];
            if (v[2] > m)
                m = v[2];
            if (m > 255.0) {
                double s = 255.0 / m;
                v[0] *= s; v[1] *= s; v[2] *= s;
            }
        }
        for (int k = 0; k < 3; k++)
            target[z * 3 + k] = v[k];
    }
    return black;
}

double color_smooth(amb_color *cs, const double *target, double dt_ms, uint8_t *out)
{
    double a = 1.0;
    if (cs->initialized && cs->smoothing_ms > 0)
        a = dt_ms > 0 ? 1.0 - exp(-dt_ms / cs->smoothing_ms) : 0.0;
    double maxdiff = 0;
    for (int i = 0; i < cs->count * 3; i++) {
        double *s = &cs->state[i];
        *s += a * (target[i] - *s);
        double d = fabs(target[i] - *s);
        maxdiff = d > maxdiff ? d : maxdiff;
        out[i] = cs->lut[(int)lround(*s)];
    }
    cs->initialized = 1;
    return maxdiff;
}

void color_reset(amb_color *cs)
{
    cs->initialized = 0;
}
