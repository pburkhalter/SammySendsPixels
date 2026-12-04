/* Frame source: TV (busctl/gdbus → samsung.tizen.dcapture) or host build (image file). */
#ifndef AMB_CAPTURE_H
#define AMB_CAPTURE_H

#include "config.h"
#include "image.h"

enum {
    CAP_OK = 0,
    CAP_ERR_EXEC = -1,    /* busctl/gdbus not startable / timeout / exit code != 0 */
    CAP_ERR_RET = -2,     /* service reports ret != 0 */
    CAP_ERR_FILE = -3,    /* file missing or not readable */
    CAP_ERR_DECODE = -4,  /* JPEG not decodable */
};

typedef struct {
    const amb_config *cfg;
    int last_ret;       /* last ret value from the service */
    double decode_ms;   /* duration of the last decode */
    char **files;       /* host build: image list */
    int nfiles, next;
} amb_capture;

int capture_open(amb_capture *cap, const amb_config *c);
/* Captures a frame into out (caller frees it with image_free). */
int capture_frame(amb_capture *cap, amb_image *out);
void capture_close(amb_capture *cap);
const char *capture_strerror(int rc);

/* Parses the reply from busctl ("iiis 0 480 270 \"/tmp/f.jpg\"") or
 * gdbus ("(0, 480, 270, '/tmp/f.jpg')").
 * Returns 0 on success (fields filled), otherwise -1. */
int capture_parse_reply(const char *s, int *ret, int *w, int *h, char *path, int pathlen);

#endif
