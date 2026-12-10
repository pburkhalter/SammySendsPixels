#include "share.h"

#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define HDR 16 /* magic, w, h, counter */

static uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }
static void wr32(uint8_t *p, uint32_t v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; }

static double mono_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
}

int share_writer_open(const char *path, int w, int h)
{
    size_t len = HDR + (size_t)w * h * 3;
    int fd = open(path, O_RDWR | O_CREAT | O_TRUNC, 0644);
    if (fd < 0)
        return -1;
    if (ftruncate(fd, (off_t)len)) {
        close(fd);
        return -1;
    }
    uint8_t *m = mmap(NULL, len, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (m == MAP_FAILED) {
        close(fd);
        return -1;
    }
    memcpy(m, "AMBS", 4);
    wr32(m + 4, (uint32_t)w);
    wr32(m + 8, (uint32_t)h);
    wr32(m + 12, 0);
    munmap(m, len);
    return fd;
}

void share_writer_put(int fd, const uint8_t *rgb, int w, int h)
{
    size_t len = HDR + (size_t)w * h * 3;
    uint8_t *m = mmap(NULL, len, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (m == MAP_FAILED)
        return;
    memcpy(m + HDR, rgb, (size_t)w * h * 3);
    wr32(m + 12, rd32(m + 12) + 1);
    munmap(m, len);
}

int share_reader_open(const char *path)
{
    int fd = open(path, O_RDONLY);
    if (fd < 0)
        return -1;
    uint8_t hdr[HDR];
    if (read(fd, hdr, HDR) != HDR || memcmp(hdr, "AMBS", 4)) {
        close(fd);
        return -1;
    }
    return fd;
}

int share_reader_get(int fd, uint8_t *dst, int *w, int *h, int timeout_ms)
{
    uint8_t hdr[HDR];
    if (pread(fd, hdr, HDR, 0) != HDR)
        return -1;
    uint32_t fw = rd32(hdr + 4), fh = rd32(hdr + 8), seen = rd32(hdr + 12);
    size_t len = HDR + (size_t)fw * fh * 3;
    uint8_t *m = mmap(NULL, len, PROT_READ, MAP_SHARED, fd, 0);
    if (m == MAP_FAILED)
        return -1;
    double end = mono_ms() + timeout_ms;
    int got = 0;
    while (mono_ms() < end) {
        if (rd32(m + 12) != seen) {
            memcpy(dst, m + HDR, (size_t)fw * fh * 3);
            *w = (int)fw;
            *h = (int)fh;
            got = 1;
            break;
        }
        struct timespec ts = {0, 3 * 1000 * 1000};
        nanosleep(&ts, NULL);
    }
    munmap(m, len);
    return got;
}
