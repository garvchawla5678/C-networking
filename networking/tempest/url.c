#include "url.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>

static int is_unreserved(unsigned char c) {
    return isalnum(c) || c == '-' || c == '.' || c == '_' || c == '~';
}

int url_encode(char *dest, const char *src, size_t maxLen) {
    if (!dest || !src || maxLen == 0) return -1;

    size_t written = 0;
    const unsigned char *p = (const unsigned char *)src;

    while (*p) {
        if (is_unreserved(*p)) {
            if (written + 1 >= maxLen) {
                return -1;
            }
            dest[written++] = *p;
        } else {
            if (written + 3 >= maxLen) {
                return -1; 
            }
            int n = snprintf(dest + written, maxLen - written, "%%%02X", *p);  // %02X means print the value as uppercase hexadecimal, minimum width 2, padding with zeroes
            if (n != 3) {
                return -1;
            }
            written += 3;
        }
        p++;
    }

    dest[written] = '\0';
    return (int)written;
}