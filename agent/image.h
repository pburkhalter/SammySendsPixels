/* RGB image buffer, JPEG decoding (stb_image) and box scaling. */
#ifndef AMB_IMAGE_H
#define AMB_IMAGE_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    int w, h;
    uint8_t *px; /* w*h*3, RGB, row-major */
} amb_image;

/* Decodes JPEG/PNG/PPM from memory. Returns 0 on success. */
int image_decode(const uint8_t *data, size_t len, amb_image *out);
int image_load_file(const char *path, amb_image *out);
void image_free(amb_image *img);
/* Area-weighted box scaling (downscaling only). dst must be allocated. */
void image_downscale(const amb_image *src, amb_image *dst);
/* Writes a binary PPM (P6). */
int image_write_ppm(const amb_image *img, const char *path);

#endif
