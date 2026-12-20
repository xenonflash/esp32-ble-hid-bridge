#include "auth.h"

#include <stdio.h>
#include <string.h>

#include "esp_random.h"

static char s_token[7];

static void generate(void)
{
    snprintf(s_token, sizeof(s_token), "%06u", (unsigned)(esp_random() % 1000000u));
}

void auth_init(void)
{
    generate();
}

void auth_rotate(void)
{
    generate();
}

const char *auth_token(void)
{
    return s_token;
}

bool auth_check(const char *token)
{
    if (!token || !s_token[0]) {
        return false;
    }
    size_t len = strlen(token);
    if (len != 6) {
        return false;
    }
    unsigned char diff = 0;
    for (int i = 0; i < 6; i++) {
        char c = token[i];
        if (c < '0' || c > '9') {
            return false;
        }
        diff |= (unsigned char)(c ^ s_token[i]);
    }
    return diff == 0;
}
