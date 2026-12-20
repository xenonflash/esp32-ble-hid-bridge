#pragma once

#include "esp_err.h"

#define HTTP_API_PORT 80

// GET  /              -> plain-text API documentation for AI clients (no auth)
// GET  /status        -> JSON status (same fields as the serial "status" command)
// POST /cmd           -> body is one JSON command object, response is the JSON reply
// /status and /cmd require the one-time code shown on the device screen:
// header "X-API-Token: <code>" (or ?token=<code> for quick curl tests).
esp_err_t http_api_start(void);
