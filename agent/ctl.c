#include "ctl.h"

#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

pid_t ctl_running(const amb_config *c)
{
    FILE *fp = fopen(c->pid_file, "r");
    if (!fp)
        return 0;
    long pid = 0;
    int ok = fscanf(fp, "%ld", &pid) == 1;
    fclose(fp);
    if (!ok || pid <= 1 || pid == (long)getpid())
        return 0;
    if (kill((pid_t)pid, 0) && errno == ESRCH)
        return 0;
    return (pid_t)pid;
}

int ctl_write_pid(const amb_config *c)
{
    char dir[AMB_STR];
    snprintf(dir, sizeof(dir), "%s", c->pid_file);
    char *slash = strrchr(dir, '/');
    if (slash && slash != dir) {
        *slash = 0;
        mkdir(dir, 0755);
    }
    FILE *fp = fopen(c->pid_file, "w");
    if (!fp)
        return -1;
    fprintf(fp, "%d\n", (int)getpid());
    return fclose(fp);
}

int ctl_stop(const amb_config *c)
{
    pid_t pid = ctl_running(c);
    if (!pid) {
        printf("not running\n");
        unlink(c->pid_file);
        return 0;
    }
    kill(pid, SIGTERM);
    for (int i = 0; i < 30; i++) {
        if (kill(pid, 0) && errno == ESRCH) {
            printf("stopped (pid %d)\n", (int)pid);
            unlink(c->pid_file);
            return 0;
        }
        usleep(100 * 1000);
    }
    kill(pid, SIGKILL);
    unlink(c->pid_file);
    printf("stopped (pid %d, SIGKILL)\n", (int)pid);
    return 0;
}

/* Reads time= and state= from the status file. */
static int read_status(const amb_config *c, long *t, char *state, size_t statelen)
{
    FILE *fp = fopen(c->status_file, "r");
    if (!fp)
        return -1;
    char line[128];
    *t = 0;
    snprintf(state, statelen, "unknown");
    while (fgets(line, sizeof(line), fp)) {
        line[strcspn(line, "\n")] = 0;
        if (!strncmp(line, "time=", 5))
            *t = strtol(line + 5, NULL, 10);
        else if (!strncmp(line, "state=", 6))
            snprintf(state, statelen, "%s", line + 6);
    }
    fclose(fp);
    return 0;
}

int ctl_status(const amb_config *c)
{
    pid_t pid = ctl_running(c);
    if (!pid) {
        printf("not running\n");
        return 3;
    }
    printf("running (pid %d)\n", (int)pid);
    FILE *fp = fopen(c->status_file, "r");
    if (fp) {
        char line[128];
        while (fgets(line, sizeof(line), fp))
            fputs(line, stdout);
        fclose(fp);
    }
    return 0;
}

int ctl_health(const amb_config *c)
{
    pid_t pid = ctl_running(c);
    if (!pid) {
        printf("UNHEALTHY: process not running\n");
        return 1;
    }
    long t;
    char state[128];
    if (read_status(c, &t, state, sizeof(state))) {
        printf("STARTING: no status yet (pid %d)\n", (int)pid);
        return 1;
    }
    long age = (long)time(NULL) - t;
    long max_age = 3L * c->stats_interval_s;
    if (age > max_age) {
        printf("UNHEALTHY: status %ld s old (max. %ld s)\n", age, max_age);
        return 1;
    }
    printf("OK: %s (pid %d, status %ld s old)\n", state, (int)pid, age);
    return 0;
}
