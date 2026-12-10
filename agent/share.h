/* Shared frame buffer: one agent captures, the others read the downscaled image.
   Lets several strips run from a single screen capture (the TV's screenshot
   service delivers only ~12 fps no matter how many processes ask). */
#ifndef AMB_SHARE_H
#define AMB_SHARE_H

#include <stdint.h>

/* Writer: creates/truncates the file and maps it. Returns fd or -1. */
int share_writer_open(const char *path, int w, int h);
/* Publishes one frame (w*h*3 RGB bytes). */
void share_writer_put(int fd, const uint8_t *rgb, int w, int h);

/* Reader: maps an existing file. Returns fd or -1. */
int share_reader_open(const char *path);
/* Waits until the frame counter changes, then copies w*h*3 bytes into dst.
   Returns 1 = new frame, 0 = timeout, -1 = error. */
int share_reader_get(int fd, uint8_t *dst, int *w, int *h, int timeout_ms);

#endif
