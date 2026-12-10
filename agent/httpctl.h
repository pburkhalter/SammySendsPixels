/* Small HTTP control interface: lets Home Assistant switch between the
   ambilight stream and its own scenes without SSH.
   GET  /status            -> {"state":"running|paused","paused":0|1,"host":"..."}
   POST /mode {"mode":"ambilight"|"scene"}  (also accepts ?mode=... or the bare word)
   POST /pause | /resume
   Disabled when [control] port = 0 (the default). */
#ifndef AMB_HTTPCTL_H
#define AMB_HTTPCTL_H

#include "config.h"
#include "sender.h"

/* Starts the listener thread. Returns 0 on success (or when disabled). */
int httpctl_start(const amb_config *c, amb_sender *snd);
/* 1 while the HTTP control has switched this output to "scene" mode. */
int httpctl_hold(void);

#endif
