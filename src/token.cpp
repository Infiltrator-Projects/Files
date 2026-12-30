// SPDX-License-Identifier: GPL-3.0-or-later
#include <infiltratr/core.h>
#include <infiltratr/token.h>

// Freestanding implementation of the Common unsigned token contract. The
// hosted implementation uses the process locale, errno and strtoull.
extern "C" bool infiltratr_parse_u64_token(const char **cursor, unsigned radix, uint64_t *value) {
    if (!cursor || !*cursor || !value || radix == 1 || radix > 36) return false;
    const char *text = *cursor;
    while (*text && infiltratr_ascii_is_space((unsigned char)*text))
        ++text;
    if ((!radix || radix == 16) && text[0] == '0' && (text[1] == 'x' || text[1] == 'X') &&
        infiltratr_ascii_is_xdigit((unsigned char)text[2])) {
        text += 2;
        radix = 16;
    }
    if (!radix) radix = *text == '0' ? 8 : 10;
    const char *start = text;
    uint64_t n = 0;
    for (;;) {
        auto c = infiltratr_ascii_to_lower((unsigned char)*text);
        unsigned digit = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'z' ? c - 'a' + 10 : 36;
        if (digit >= radix) break;
        if (n > (UINT64_MAX - digit) / radix) return false;
        n = n * radix + digit;
        ++text;
    }
    if (start == text) return false;
    *cursor = text;
    *value = n;
    return true;
}
