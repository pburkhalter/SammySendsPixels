/* Process control in the binary itself (Samsung's bash does not run unsigned scripts). */
#ifndef AMB_CTL_H
#define AMB_CTL_H

#include "config.h"

#include <sys/types.h>

/* PID of the running agent according to pid_file, otherwise 0. */
pid_t ctl_running(const amb_config *c);
/* Writes our own PID to pid_file. */
int ctl_write_pid(const amb_config *c);
/* SIGTERM, SIGKILL after 3 s. Returns 0 (even if nothing was running). */
int ctl_stop(const amb_config *c);
/* Prints process and status info. Returns 0 = running, 3 = not running. */
int ctl_status(const amb_config *c);
/* Returns 0 = healthy (process alive, status current), otherwise 1. */
int ctl_health(const amb_config *c);

#endif
