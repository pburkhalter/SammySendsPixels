/* LED output: driver abstraction with "ddp" (WLED controller) and "mock" (log). */
#ifndef AMB_OUTPUT_H
#define AMB_OUTPUT_H

#include "config.h"

#include <netinet/in.h>
#include <stddef.h>
#include <stdint.h>

#define DDP_HEADER_LEN 10
#define DDP_FLAGS_VER1 0x40
#define DDP_FLAGS_PUSH 0x01
#define DDP_TYPE_RGB8 0x0B /* type RGB (001), 8 bits per channel (011) */
#define DDP_MAX_DATA 1440

/* Builds a DDP packet (header + data). Returns: packet length or -1. */
int ddp_build(uint8_t *buf, size_t buflen, uint8_t seq, uint8_t dest, uint32_t offset,
              const uint8_t *data, uint16_t len);

typedef struct amb_output amb_output;

struct amb_output {
    const char *name;
    /* pixels: LED data (RGB, leds*3 bytes). Returns 0 = sent. */
    int (*send)(amb_output *o, const uint8_t *pixels, int leds);
    void (*close)(amb_output *o);
    /* state */
    int fd;
    uint8_t seq;
    uint8_t dest;
    uint32_t offset; /* DDP byte offset (pixels * 3) */
    int group;          /* LEDs per zone (mock log) */
    double last_log_ms; /* mock: time of the last log line */
    unsigned long sent, errors;
    int consecutive_errors;
    struct sockaddr_in addr;
};

int output_open(amb_output *o, const amb_config *c);

#endif
