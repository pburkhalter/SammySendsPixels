#include "capture.h"
#include "log.h"
#include "timeutil.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

const char *capture_strerror(int rc)
{
    switch (rc) {
    case CAP_OK:
        return "ok";
    case CAP_ERR_EXEC:
        return "D-Bus call failed";
    case CAP_ERR_RET:
        return "service reported an error (ret != 0)";
    case CAP_ERR_FILE:
        return "frame file not readable";
    case CAP_ERR_DECODE:
        return "frame not decodable";
    }
    return "unknown";
}

/* Copies the content between two quote characters q (may be empty). */
static int quoted(const char *s, char q, char *out, int outlen)
{
    if (*s != q)
        return -1;
    const char *e = strchr(s + 1, q);
    if (!e || e - s - 1 >= outlen)
        return -1;
    memcpy(out, s + 1, (size_t)(e - s - 1));
    out[e - s - 1] = 0;
    return 0;
}

int capture_parse_reply(const char *s, int *ret, int *w, int *h, char *path, int pathlen)
{
    int n = 0;
    while (*s == ' ' || *s == '\n')
        s++;
    /* busctl: iiis 0 480 270 "/tmp/amb_frame.jpg"  (error: iiis -2 0 0 "") */
    if (!strncmp(s, "iiis ", 5)) {
        if (sscanf(s, "iiis %d %d %d %n", ret, w, h, &n) != 3 || !n)
            return -1;
        return quoted(s + n, '"', path, pathlen);
    }
    /* gdbus: "(0, 480, 270, '/tmp/x.jpg')" or "(int32 0, int32 480, ...)" */
    char buf[512];
    int j = 0;
    for (int i = 0; s[i] && j < (int)sizeof(buf) - 1; i++) {
        if (!strncmp(s + i, "int32 ", 6)) {
            i += 5;
            continue;
        }
        buf[j++] = s[i];
    }
    buf[j] = 0;
    if (sscanf(buf, "(%d, %d, %d, %n", ret, w, h, &n) != 3 || !n)
        return -1;
    return quoted(buf + n, '\'', path, pathlen);
}

static int read_file(const char *path, uint8_t **data, size_t *len)
{
    int fd = open(path, O_RDONLY);
    if (fd < 0)
        return -1;
    struct stat st;
    if (fstat(fd, &st) || st.st_size <= 0 || st.st_size > 16 * 1024 * 1024) {
        close(fd);
        return -1;
    }
    *len = (size_t)st.st_size;
    *data = malloc(*len);
    size_t got = 0;
    while (*data && got < *len) {
        ssize_t r = read(fd, *data + got, *len - got);
        if (r <= 0)
            break;
        got += (size_t)r;
    }
    close(fd);
    if (!*data || got != *len) {
        free(*data);
        *data = NULL;
        return -1;
    }
    return 0;
}

#ifndef HOST

/* Runs busctl or gdbus without a shell, reads stdout with a timeout.
 * Returns: the tool's exit code or -1. */
static int run_capture_tool(const amb_config *c, char *out, size_t outlen)
{
    char w[16], h[16], q[16];
    snprintf(w, sizeof(w), "%d", c->width);
    snprintf(h, sizeof(h), "%d", c->height);
    snprintf(q, sizeof(q), "%d", c->jpeg_quality);
    /* Args: app_type=0, capture_mode=0 (full screen), comp_type=1 (JPEG), w, h, q, dir, name */
    char *busctl_argv[] = {(char *)c->busctl, "call", "samsung.tizen.dcapture",
                           "/samsung/tizen/dcapture", "samsung.tizen.dcapture",
                           "RequestCaptureToFileSync", "iiiiiiss", "0", "0", "1", w, h, q,
                           (char *)c->dir, (char *)c->file_name, NULL};
    char *gdbus_argv[] = {(char *)c->gdbus, "call", "--system", "--dest",
                          "samsung.tizen.dcapture", "--object-path", "/samsung/tizen/dcapture",
                          "--method", "samsung.tizen.dcapture.RequestCaptureToFileSync", "0", "0",
                          "1", w, h, q, (char *)c->dir, (char *)c->file_name, NULL};
    char **argv = strcmp(c->method, "busctl") ? gdbus_argv : busctl_argv;
    int pfd[2];
    if (pipe(pfd))
        return -1;
    pid_t pid = fork();
    if (pid < 0) {
        close(pfd[0]);
        close(pfd[1]);
        return -1;
    }
    if (pid == 0) {
        dup2(pfd[1], STDOUT_FILENO);
        int devnull = open("/dev/null", O_WRONLY);
        if (devnull >= 0)
            dup2(devnull, STDERR_FILENO);
        close(pfd[0]);
        close(pfd[1]);
        execv(argv[0], argv);
        _exit(127);
    }
    close(pfd[1]);

    size_t used = 0;
    double deadline = now_ms() + c->timeout_ms;
    int timed_out = 0;
    for (;;) {
        int left = (int)(deadline - now_ms());
        if (left <= 0) {
            timed_out = 1;
            break;
        }
        struct pollfd p = {pfd[0], POLLIN, 0};
        int pr = poll(&p, 1, left);
        if (pr < 0 && errno == EINTR)
            continue;
        if (pr <= 0) {
            timed_out = pr == 0;
            break;
        }
        ssize_t r = read(pfd[0], out + used, outlen - 1 - used);
        if (r < 0 && errno == EINTR)
            continue;
        if (r <= 0)
            break;
        used += (size_t)r;
        if (used >= outlen - 1)
            break;
    }
    out[used] = 0;
    close(pfd[0]);
    if (timed_out) {
        kill(pid, SIGKILL);
        log_msg(LOG_WARN, "%s: timeout after %d ms", c->method, c->timeout_ms);
    }
    int status;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR)
        ;
    if (timed_out || !WIFEXITED(status))
        return -1;
    return WEXITSTATUS(status);
}

int capture_open(amb_capture *cap, const amb_config *c)
{
    memset(cap, 0, sizeof(*cap));
    cap->cfg = c;
    const char *tool = strcmp(c->method, "busctl") ? c->gdbus : c->busctl;
    if (access(tool, X_OK)) {
        log_msg(LOG_ERROR, "capture.%s '%s' not executable", c->method, tool);
        return -1;
    }
    return 0;
}

int capture_frame(amb_capture *cap, amb_image *out)
{
    const amb_config *c = cap->cfg;
    char reply[512], path[256];
    int ret, w, h;
    int ec = run_capture_tool(c, reply, sizeof(reply));
    if (ec != 0) {
        log_msg(LOG_DEBUG, "%s exit=%d", c->method, ec);
        return CAP_ERR_EXEC;
    }
    if (capture_parse_reply(reply, &ret, &w, &h, path, sizeof(path))) {
        reply[strcspn(reply, "\n")] = 0;
        log_msg(LOG_WARN, "unexpected %s reply: %.120s", c->method, reply);
        return CAP_ERR_EXEC;
    }
    cap->last_ret = ret;
    if (ret != 0)
        return CAP_ERR_RET;
    /* Only read and delete files in the configured directory. */
    size_t dl = strlen(c->dir);
    if (strncmp(path, c->dir, dl) || path[dl] != '/' || strstr(path, "..")) {
        log_msg(LOG_WARN, "frame path outside %s: %s", c->dir, path);
        return CAP_ERR_FILE;
    }
    uint8_t *data;
    size_t len;
    int rr = read_file(path, &data, &len);
    unlink(path);
    if (rr)
        return CAP_ERR_FILE;
    double t0 = now_ms();
    int dr = image_decode(data, len, out);
    cap->decode_ms = now_ms() - t0;
    free(data);
    return dr ? CAP_ERR_DECODE : CAP_OK;
}

void capture_close(amb_capture *cap)
{
    (void)cap;
}

#else /* HOST: frames from a file or directory (cyclic) */

static int cmpstr(const void *a, const void *b)
{
    return strcmp(*(char *const *)a, *(char *const *)b);
}

static int is_image(const char *name)
{
    const char *dot = strrchr(name, '.');
    return dot && (!strcasecmp(dot, ".jpg") || !strcasecmp(dot, ".jpeg") ||
                   !strcasecmp(dot, ".png") || !strcasecmp(dot, ".ppm"));
}

int capture_open(amb_capture *cap, const amb_config *c)
{
    memset(cap, 0, sizeof(*cap));
    cap->cfg = c;
    struct stat st;
    if (!c->host_image[0] || stat(c->host_image, &st)) {
        log_msg(LOG_ERROR, "capture.host_image '%s' not found", c->host_image);
        return -1;
    }
    if (!S_ISDIR(st.st_mode)) {
        cap->files = malloc(sizeof(char *));
        cap->files[0] = strdup(c->host_image);
        cap->nfiles = 1;
        return 0;
    }
    DIR *d = opendir(c->host_image);
    if (!d)
        return -1;
    struct dirent *e;
    while ((e = readdir(d))) {
        if (!is_image(e->d_name))
            continue;
        cap->files = realloc(cap->files, sizeof(char *) * (size_t)(cap->nfiles + 1));
        size_t n = strlen(c->host_image) + strlen(e->d_name) + 2;
        cap->files[cap->nfiles] = malloc(n);
        snprintf(cap->files[cap->nfiles], n, "%s/%s", c->host_image, e->d_name);
        cap->nfiles++;
    }
    closedir(d);
    if (!cap->nfiles) {
        log_msg(LOG_ERROR, "no images in %s", c->host_image);
        return -1;
    }
    qsort(cap->files, (size_t)cap->nfiles, sizeof(char *), cmpstr);
    return 0;
}

int capture_frame(amb_capture *cap, amb_image *out)
{
    const char *path = cap->files[cap->next];
    cap->next = (cap->next + 1) % cap->nfiles;
    uint8_t *data;
    size_t len;
    if (read_file(path, &data, &len))
        return CAP_ERR_FILE;
    double t0 = now_ms();
    int dr = image_decode(data, len, out);
    cap->decode_ms = now_ms() - t0;
    free(data);
    return dr ? CAP_ERR_DECODE : CAP_OK;
}

void capture_close(amb_capture *cap)
{
    for (int i = 0; i < cap->nfiles; i++)
        free(cap->files[i]);
    free(cap->files);
    cap->files = NULL;
    cap->nfiles = 0;
}

#endif
