// Ephemeral access code shown on the device screen; required by the HTTP API.
#pragma once

#include <stdbool.h>

// Generate the initial code (RAM only, never persisted).
void auth_init(void);

// Generate a new random code (called on every successful Wi-Fi connection).
void auth_rotate(void);

// 6 decimal digits, e.g. "482913" (zero-padded, always 6 chars).
const char *auth_token(void);

// Constant-time comparison; empty/NULL never matches.
bool auth_check(const char *token);
