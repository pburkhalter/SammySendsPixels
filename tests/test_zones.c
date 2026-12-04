/* Unit tests: topology, sampling, scaling, gamma, EMA, black image. */
#include "testlib.h"
#include "zones.h"

#include <stdlib.h>
#include <string.h>

static void test_default_layout(void)
{
    amb_config c;
    config_defaults(&c); /* H6199: left 7, top 24, right 7, from bottom-left, cw */
    amb_layout l;
    CHECK_EQ(layout_build(&c, 96, 54, &l), 0);
    CHECK_EQ(l.count, 38);
    /* zone 0: bottom left */
    CHECK_EQ(l.rects[0].x0, 0);
    CHECK_EQ(l.rects[0].y1, 54);
    /* zone 6: top left */
    CHECK_EQ(l.rects[6].y0, 0);
    CHECK_EQ(l.rects[6].x0, 0);
    /* zones 7..30: top, left → right, 4 px wide each, 6 px deep (0.12 × 54 ≈ 6) */
    CHECK_EQ(l.rects[7].x0, 0);
    CHECK_EQ(l.rects[7].x1, 4);
    CHECK_EQ(l.rects[7].y1, 6);
    CHECK_EQ(l.rects[30].x1, 96);
    /* zones 31..37: right, top → bottom; width 0.12 × 96 ≈ 12 px */
    CHECK_EQ(l.rects[31].y0, 0);
    CHECK_EQ(l.rects[31].x0, 84);
    CHECK_EQ(l.rects[37].y1, 54);
    /* sides without gaps */
    for (int i = 1; i < 7; i++)
        CHECK_EQ(l.rects[i].y1, l.rects[i - 1].y0);
    for (int i = 8; i < 31; i++)
        CHECK_EQ(l.rects[i].x0, l.rects[i - 1].x1);
    layout_free(&l);
}

static void test_ccw_start_bottom_right(void)
{
    amb_config c;
    config_defaults(&c);
    c.start = CORNER_BR;
    c.clockwise = 0;
    amb_layout l;
    CHECK_EQ(layout_build(&c, 96, 54, &l), 0);
    /* counter-clockwise from bottom-right: right bottom → top, then top right → left */
    CHECK_EQ(l.rects[0].x1, 96);
    CHECK_EQ(l.rects[0].y1, 54);
    CHECK_EQ(l.rects[6].y0, 0);
    CHECK_EQ(l.rects[7].x1, 96);
    CHECK_EQ(l.rects[7].y0, 0);
    CHECK_EQ(l.rects[30].x0, 0);
    CHECK_EQ(l.rects[31].x0, 0); /* top left */
    CHECK_EQ(l.rects[31].y0, 0);
    CHECK_EQ(l.rects[37].y1, 54);
    layout_free(&l);
}

static void test_four_sides_with_corners(void)
{
    amb_config c;
    config_defaults(&c);
    c.left = c.right = 4;
    c.top = c.bottom = 8;
    c.corner_zones = 1;
    CHECK_EQ(config_zone_count(&c), 28);
    amb_layout l;
    CHECK_EQ(layout_build(&c, 96, 54, &l), 0);
    CHECK_EQ(l.count, 28);
    /* order from bottom-left cw: left(4), corner TL, top(8), corner TR, right(4), corner BR,
     * bottom(8), corner BL */
    amb_rect tl = l.rects[4];
    CHECK_EQ(tl.x0, 0);
    CHECK_EQ(tl.y0, 0);
    CHECK_EQ(l.rects[5].x0, tl.x1); /* top starts after the corner */
    amb_rect bl = l.rects[27];
    CHECK_EQ(bl.x0, 0);
    CHECK_EQ(bl.y1, 54);
    layout_free(&l);

    /* corners only between populated sides: without bottom only TL and TR */
    c.bottom = 0;
    CHECK_EQ(config_zone_count(&c), 4 + 8 + 4 + 2);
}

static void test_sample_and_luma(void)
{
    amb_image img = {4, 2, calloc(4 * 2 * 3, 1)};
    for (int i = 0; i < 8; i++) {
        img.px[i * 3] = (i % 4) < 2 ? 200 : 0;
        img.px[i * 3 + 2] = (i % 4) < 2 ? 0 : 100;
    }
    amb_rect r[2] = {{0, 0, 2, 2}, {1, 0, 3, 1}};
    amb_layout l = {2, r};
    double out[6];
    zones_sample(&l, &img, out);
    CHECK_EQ((int)out[0], 200);
    CHECK_EQ((int)out[2], 0);
    CHECK_EQ((int)out[3], 100); /* half 200/0 */
    CHECK_EQ((int)out[5], 50);
    double luma = image_mean_luma(&img);
    CHECK(luma > 0.5 * (0.299 * 200 + 0.114 * 100) - 0.01);
    CHECK(luma < 0.5 * (0.299 * 200 + 0.114 * 100) + 0.01);
    free(img.px);
}

static void test_downscale(void)
{
    amb_image src = {480, 270, malloc(480 * 270 * 3)};
    for (int y = 0; y < 270; y++)
        for (int x = 0; x < 480; x++) {
            uint8_t *p = src.px + (y * 480 + x) * 3;
            p[0] = x < 240 ? 255 : 0;
            p[1] = 77;
            p[2] = (x + y) % 2 ? 255 : 0; /* checkerboard, 5×5 block → 12/25 or 13/25 */
        }
    amb_image dst = {96, 54, malloc(96 * 54 * 3)};
    image_downscale(&src, &dst);
    CHECK_EQ(dst.px[0], 255);
    CHECK_EQ(dst.px[1], 77);
    CHECK(dst.px[2] == 122 || dst.px[2] == 133);
    CHECK_EQ(dst.px[(10 * 96 + 95) * 3], 0);
    /* non-integer ratio: 320 → 96 */
    amb_image s2 = {320, 180, malloc(320 * 180 * 3)};
    memset(s2.px, 90, 320 * 180 * 3);
    image_downscale(&s2, &dst);
    int all90 = 1;
    for (int i = 0; i < 96 * 54 * 3; i++)
        all90 &= dst.px[i] == 90;
    CHECK(all90);
    free(src.px);
    free(s2.px);
    free(dst.px);
}

static void test_gamma(void)
{
    CHECK_EQ(color_gamma(0, 2.2), 0);
    CHECK_EQ(color_gamma(255, 2.2), 255);
    CHECK_EQ(color_gamma(128, 2.2), 56);
    CHECK_EQ(color_gamma(128, 1.0), 128);
    CHECK_EQ(color_gamma(-5, 2.2), 0);
    CHECK_EQ(color_gamma(300, 2.2), 255);
    /* monotonic */
    int mono = 1;
    for (int i = 1; i < 256; i++)
        mono &= color_gamma(i, 2.2) >= color_gamma(i - 1, 2.2);
    CHECK(mono);
}

/* dt after which the EMA with time constant tau covers exactly half the distance */
#define HALF(tau) ((tau)*0.69314718055994530942)

static void test_black_detection(void)
{
    amb_config c;
    config_defaults(&c);
    c.saturation = 1.0;
    c.black_frames = 3;
    c.black_threshold = 6;
    amb_color cs;
    CHECK_EQ(color_init(&cs, &c, 1), 0);
    double dark[3] = {2, 2, 2}, white[3] = {200, 200, 200}, t[3];
    /* only from the 3rd dark frame does the image count as black, target then 0 */
    CHECK_EQ(color_target(&cs, dark, 2, t), 0);
    CHECK(t[0] > 1.9 && t[0] < 2.1);
    CHECK_EQ(color_target(&cs, dark, 2, t), 0);
    CHECK_EQ(color_target(&cs, dark, 2, t), 1);
    CHECK(t[0] == 0 && t[1] == 0 && t[2] == 0);
    /* a bright frame ends the black phase immediately */
    CHECK_EQ(color_target(&cs, white, 200, t), 0);
    CHECK(t[0] > 199.9);
    color_free(&cs);
}

static void test_smoothing_time_based(void)
{
    amb_config c;
    config_defaults(&c);
    c.gamma = 1.0;
    c.smoothing_ms = 100;
    amb_color cs;
    CHECK_EQ(color_init(&cs, &c, 1), 0);
    uint8_t out[3];
    double white[3] = {200, 200, 200}, zero[3] = {0, 0, 0};

    color_smooth(&cs, white, 10, out); /* no prior state: straight to the target */
    CHECK_EQ(out[0], 200);
    double d = color_smooth(&cs, zero, HALF(100), out); /* half the distance */
    CHECK_EQ(out[0], 100);
    CHECK(d > 99.9 && d < 100.1);
    color_smooth(&cs, white, HALF(100), out); /* → 150 */
    CHECK_EQ(out[0], 150);

    /* independent of the send rate: 10 × 10 ms == 1 × 100 ms */
    double one = 0, many = 0;
    color_reset(&cs);
    color_smooth(&cs, zero, 0, out);
    color_smooth(&cs, white, 100, out);
    one = cs.state[0];
    color_reset(&cs);
    color_smooth(&cs, zero, 0, out);
    for (int i = 0; i < 10; i++)
        color_smooth(&cs, white, 10, out);
    many = cs.state[0];
    CHECK(one - many < 1e-9 && many - one < 1e-9);
    CHECK(one > 126.4 && one < 126.5); /* 200 × (1 − e^−1) */

    /* dt = 0 changes nothing; after a long time the target is reached */
    double before = cs.state[0];
    color_smooth(&cs, zero, 0, out);
    CHECK(cs.state[0] == before);
    CHECK(color_smooth(&cs, zero, 5000, out) < 0.01);
    CHECK_EQ(out[0], 0);

    /* smoothing_ms = 0: no smoothing */
    cs.smoothing_ms = 0;
    color_smooth(&cs, white, 1, out);
    CHECK_EQ(out[0], 200);
    color_free(&cs);
}

static void test_saturation_brightness(void)
{
    amb_config c;
    config_defaults(&c);
    c.gamma = 1.0;
    c.saturation = 0.0;
    c.brightness = 0.5;
    amb_color cs;
    color_init(&cs, &c, 1);
    uint8_t out[3];
    double red[3] = {200, 0, 0}, t[3];
    color_target(&cs, red, 100, t);
    color_smooth(&cs, t, 0, out);
    /* saturation 0 → gray with luma 0.299 × 200 = 59.8, brightness 0.5 → 30 */
    CHECK_EQ(out[0], 30);
    CHECK_EQ(out[1], 30);
    CHECK_EQ(out[2], 30);
    color_free(&cs);
}

int main(void)
{
    RUN(test_default_layout);
    RUN(test_ccw_start_bottom_right);
    RUN(test_four_sides_with_corners);
    RUN(test_sample_and_luma);
    RUN(test_downscale);
    RUN(test_gamma);
    RUN(test_black_detection);
    RUN(test_smoothing_time_based);
    RUN(test_saturation_brightness);
    TEST_DONE();
}
