// JSON command protocol shared by the USB serial channel and the HTTP API.
#pragma once

#define FW_VERSION "1.0"

// Execute one JSON command object (e.g. {"cmd":"text","text":"hi"}).
// Returns a malloc'd response JSON string WITHOUT trailing newline; caller frees it.
char *commands_execute(const char *json_line);
