/* Small HTTP control interface: lets Home Assistant switch each strip between
   the ambilight stream and its own scenes, without SSH.
   GET  /status                     -> {"count":N,"strips":[{"state":"running","host":"..."},...]}
   POST /mode {"mode":"ambilight"|"scene"}            applies to every strip
   POST /mode?strip=2 {"mode":"..."}                  only that strip (1-based)
   POST /pause?strip=N | /resume?strip=N
   Disabled when [control] port = 0 (the default). */
#ifndef AMB_HTTPCTL_H
#define AMB_HTTPCTL_H

#include "config.h"
#include "sender.h"

#define AMB_MAX_SENDERS 8

/* Starts the listener thread. Returns 0 on success (or when disabled). */
int httpctl_start(const amb_config *c, amb_sender **senders, int nstrips);
/* 1 while the HTTP control has switched strip i to "scene" mode. */
int httpctl_hold(int strip);

#endif
