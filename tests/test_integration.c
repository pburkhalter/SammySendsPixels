/* Integration test: synthetic image (encoded as PPM) → decoding → 96×54 →
 * zones → color → expected zone colors in strip order. */
#include "image.h"
#include "testlib.h"
#include "zones.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define W 480
#define H 270

/* Thirds: left red, middle green, right blue (TV delivers 480×270). */
static uint8_t *make_ppm(size_t *len)
{
    char hdr[32];
    int hl = snprintf(hdr, sizeof(hdr), "P6\n%d %d\n255\n", W, H);
    *len = (size_t)hl + W * H * 3;
    uint8_t *buf = malloc(*len);
    memcpy(buf, hdr, (size_t)hl);
    uint8_t *px = buf + hl;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            uint8_t *p = px + (y * W + x) * 3;
            p[0] = x < W / 3 ? 255 : 0;
            p[1] = x >= W / 3 && x < 2 * W / 3 ? 255 : 0;
            p[2] = x >= 2 * W / 3 ? 255 : 0;
        }
    return buf;
}

static int is(const uint8_t *c, int r, int g, int b)
{
    return c[0] == r && c[1] == g && c[2] == b;
}

static void test_synthetic_frame(void)
{
    amb_config c;
    config_defaults(&c);
    c.saturation = 1.0;
    size_t len;
    uint8_t *ppm = make_ppm(&len);
    amb_image frame;
    CHECK_EQ(image_decode(ppm, len, &frame), 0);
    CHECK_EQ(frame.w, W);

    amb_image scaled = {96, 54, malloc(96 * 54 * 3)};
    image_downscale(&frame, &scaled);
    amb_layout l;
    layout_build(&c, 96, 54, &l);
    amb_color cs;
    color_init(&cs, &c, l.count);
    double raw[38 * 3], t[38 * 3];
    uint8_t out[38 * 3];
    zones_sample(&l, &scaled, raw);
    CHECK_EQ(color_target(&cs, raw, image_mean_luma(&scaled), t), 0);
    color_smooth(&cs, t, 0, out);

    int ok = 1;
    for (int z = 0; z < 7; z++) /* left: red */
        ok &= is(out + z * 3, 255, 0, 0);
    CHECK(ok);
    ok = 1;
    for (int z = 7; z < 15; z++) /* top, first third: red */
        ok &= is(out + z * 3, 255, 0, 0);
    for (int z = 15; z < 23; z++) /* top, middle: green */
        ok &= is(out + z * 3, 0, 255, 0);
    for (int z = 23; z < 31; z++) /* top, last third: blue */
        ok &= is(out + z * 3, 0, 0, 255);
    CHECK(ok);
    ok = 1;
    for (int z = 31; z < 38; z++) /* right: blue */
        ok &= is(out + z * 3, 0, 0, 255);
    CHECK(ok);

    /* gamma 2.2 on a mixed color: gray 128 → 56 */
    memset(scaled.px, 128, 96 * 54 * 3);
    zones_sample(&l, &scaled, raw);
    color_reset(&cs);
    color_target(&cs, raw, image_mean_luma(&scaled), t);
    color_smooth(&cs, t, 0, out);
    CHECK_EQ(out[0], 56);

    color_free(&cs);
    layout_free(&l);
    image_free(&frame);
    free(scaled.px);
    free(ppm);
}

static void test_black_frame_turns_leds_off(void)
{
    amb_config c;
    config_defaults(&c);
    amb_layout l;
    layout_build(&c, 96, 54, &l);
    amb_color cs;
    color_init(&cs, &c, l.count);
    amb_image img = {96, 54, malloc(96 * 54 * 3)};
    double raw[38 * 3], t[38 * 3];
    uint8_t out[38 * 3];
    memset(img.px, 200, 96 * 54 * 3);
    zones_sample(&l, &img, raw);
    color_target(&cs, raw, image_mean_luma(&img), t);
    color_smooth(&cs, t, 0, out);
    CHECK_EQ(out[0], 149); /* 255 × (200/255)^2.2 = 149.4 */
    /* DRM/standby: almost black image with noise (luma ~3) → off after smoothing
     * (30 frames of 100 ms, smoothing 100 ms) */
    for (int i = 0; i < 96 * 54 * 3; i++)
        img.px[i] = (uint8_t)(i % 7);
    int black = 0;
    for (int f = 0; f < 30; f++) {
        zones_sample(&l, &img, raw);
        black = color_target(&cs, raw, image_mean_luma(&img), t);
        color_smooth(&cs, t, 100, out);
    }
    CHECK_EQ(black, 1);
    int off = 1;
    for (int i = 0; i < 38 * 3; i++)
        off &= out[i] == 0;
    CHECK(off);
    color_free(&cs);
    layout_free(&l);
    free(img.px);
}

int main(void)
{
    RUN(test_synthetic_frame);
    RUN(test_black_frame_turns_leds_off);
    TEST_DONE();
}
