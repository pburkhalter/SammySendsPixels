/* Unit tests: TOML subset and validation. */
#include "config.h"
#include "testlib.h"

#include <stdio.h>
#include <string.h>
#include <unistd.h>

static const char *write_tmp(const char *content)
{
    static char path[64];
    snprintf(path, sizeof(path), "/tmp/amb_test_%d.toml", (int)getpid());
    FILE *fp = fopen(path, "w");
    fputs(content, fp);
    fclose(fp);
    return path;
}

static void test_parse(void)
{
    amb_config c;
    char err[256];
    config_defaults(&c);
    const char *p = write_tmp("# comment\n"
                              "[agent]\nfps = 12.5  # inline\n"
                              "[topology]\nleft = 5\nstart = \"top-right\"\ndirection = \"ccw\"\n"
                              "[output]\ndriver = \"mock\"\nhost = \"10.0.0.#1\"\n"
                              "[color]\nunknown = 3\n");
    CHECK_EQ(config_load(&c, p, err, sizeof(err)), 0);
    CHECK(c.fps > 12.49 && c.fps < 12.51);
    CHECK_EQ(c.left, 5);
    CHECK_EQ(c.start, CORNER_TR);
    CHECK_EQ(c.clockwise, 0);
    CHECK(!strcmp(c.driver, "mock"));
    CHECK(!strcmp(c.host, "10.0.0.#1")); /* '#' inside strings is not a comment */
    CHECK_EQ(c.top, 24);                 /* default is kept */
    unlink(p);
}

static void test_errors(void)
{
    amb_config c;
    char err[256];
    config_defaults(&c);
    const char *p = write_tmp("[topology]\nleft = seven\n");
    CHECK_EQ(config_load(&c, p, err, sizeof(err)), -1);
    CHECK(strstr(err, ":2:") != NULL);
    p = write_tmp("[topology]\nstart = \"middle\"\n");
    CHECK_EQ(config_load(&c, p, err, sizeof(err)), -1);
    p = write_tmp("[topology\n");
    CHECK_EQ(config_load(&c, p, err, sizeof(err)), -1);
    unlink(p);
    CHECK_EQ(config_load(&c, "/does/not/exist.toml", err, sizeof(err)), -1);
}

static void test_validate(void)
{
    amb_config c;
    char err[256];
    config_defaults(&c);
    snprintf(c.host_image, sizeof(c.host_image), "x.jpg");
    CHECK_EQ(config_validate(&c, err, sizeof(err)), 0);
    CHECK_EQ(config_zone_count(&c), 38);
    c.top = 200; /* 214 zones × 3 = 642 LEDs > 480 per packet */
    CHECK_EQ(config_validate(&c, err, sizeof(err)), -1);
    config_defaults(&c);
    c.smoothing_ms = -1;
    CHECK_EQ(config_validate(&c, err, sizeof(err)), -1);
    config_defaults(&c);
    snprintf(c.driver, sizeof(c.driver), "serial");
    CHECK_EQ(config_validate(&c, err, sizeof(err)), -1);
    config_defaults(&c);
    c.rate_hz = 5; /* slower than the capture */
    CHECK_EQ(config_validate(&c, err, sizeof(err)), -1);
}

int main(void)
{
    RUN(test_parse);
    RUN(test_errors);
    RUN(test_validate);
    TEST_DONE();
}
