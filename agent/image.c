#include "image.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_ONLY_PNM
#define STBI_NO_STDIO
#define STB_IMAGE_IMPLEMENTATION
#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-function"
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#include "stb_image.h"
#if defined(__clang__)
#pragma clang diagnostic pop
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

int image_decode(const uint8_t *data, size_t len, amb_image *out)
{
    int w, h, n;
    uint8_t *px = stbi_load_from_memory(data, (int)len, &w, &h, &n, 3);
    if (!px)
        return -1;
    out->w = w;
    out->h = h;
    out->px = px;
    return 0;
}

int image_load_file(const char *path, amb_image *out)
{
    FILE *fp = fopen(path, "rb");
    if (!fp)
        return -1;
    fseek(fp, 0, SEEK_END);
    long len = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    if (len <= 0) {
        fclose(fp);
        return -1;
    }
    uint8_t *buf = malloc((size_t)len);
    int rc = -1;
    if (buf && fread(buf, 1, (size_t)len, fp) == (size_t)len)
        rc = image_decode(buf, (size_t)len, out);
    free(buf);
    fclose(fp);
    return rc;
}

void image_free(amb_image *img)
{
    stbi_image_free(img->px);
    img->px = NULL;
    img->w = img->h = 0;
}

void image_downscale(const amb_image *src, amb_image *dst)
{
    /* Each target pixel averages the source area [x0,x1)×[y0,y1) with sub-pixel weights,
     * computed in fixed point (unit 1/dw or 1/dh source pixel). */
    const int sw = src->w, sh = src->h, dw = dst->w, dh = dst->h;
    for (int dy = 0; dy < dh; dy++) {
        long y0 = (long)dy * sh, y1 = (long)(dy + 1) * sh; /* in 1/dh */
        for (int dx = 0; dx < dw; dx++) {
            long x0 = (long)dx * sw, x1 = (long)(dx + 1) * sw; /* in 1/dw */
            unsigned long long acc[3] = {0, 0, 0}, wsum = 0;
            for (long sy = y0 / dh; sy * dh < y1 && sy < sh; sy++) {
                long a = sy * dh > y0 ? sy * dh : y0;
                long b = (sy + 1) * dh < y1 ? (sy + 1) * dh : y1;
                long wy = b - a;
                for (long sx = x0 / dw; sx * dw < x1 && sx < sw; sx++) {
                    long c = sx * dw > x0 ? sx * dw : x0;
                    long d = (sx + 1) * dw < x1 ? (sx + 1) * dw : x1;
                    unsigned long long wgt = (unsigned long long)(wy * (d - c));
                    const uint8_t *p = src->px + ((size_t)sy * sw + sx) * 3;
                    acc[0] += p[0] * wgt;
                    acc[1] += p[1] * wgt;
                    acc[2] += p[2] * wgt;
                    wsum += wgt;
                }
            }
            uint8_t *q = dst->px + ((size_t)dy * dw + dx) * 3;
            for (int k = 0; k < 3; k++)
                q[k] = (uint8_t)((acc[k] + wsum / 2) / wsum);
        }
    }
}

int image_write_ppm(const amb_image *img, const char *path)
{
    FILE *fp = fopen(path, "wb");
    if (!fp)
        return -1;
    fprintf(fp, "P6\n%d %d\n255\n", img->w, img->h);
    size_t n = (size_t)img->w * img->h * 3;
    int rc = fwrite(img->px, 1, n, fp) == n ? 0 : -1;
    if (fclose(fp))
        rc = -1;
    return rc;
}
