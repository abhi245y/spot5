/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdint.h>
#include <sys/types.h>

typedef struct elfldr_payload_resources {
  intptr_t page;
  int master, victim, pipe0, pipe1;
  int pipe_unknown;
} elfldr_payload_resources;

void elfldr_payload_release(pid_t pid, elfldr_payload_resources* resources);
