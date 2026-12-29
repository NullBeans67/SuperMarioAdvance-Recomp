#include "recomp_net/net_text.h"

#include "platform/rnet_platform.h"

#include <string.h>

/* One character at `s` (NUL-terminated). Returns its length, 0 if malformed. */
static size_t utf8_read(const unsigned char *s, rnet_u32 *cp)
{
    size_t n, i;
    rnet_u32 v;
    if (s[0] < 0x80u) {
        *cp = s[0];
        return 1;
    }
    if (s[0] >= 0xC2u && s[0] <= 0xDFu) {
        n = 2;
        v = s[0] & 0x1Fu;
    } else if (s[0] >= 0xE0u && s[0] <= 0xEFu) {
        n = 3;
        v = s[0] & 0x0Fu;
    } else if (s[0] >= 0xF0u && s[0] <= 0xF4u) {
        n = 4;
        v = s[0] & 0x07u;
    } else {
        return 0;
    }
    for (i = 1; i < n; ++i) {
        if ((s[i] & 0xC0u) != 0x80u) /* also stops at the NUL */
            return 0;
        v = (v << 6) | (s[i] & 0x3Fu);
    }
    if ((n == 3 && v < 0x800u) || (n == 4 && v < 0x10000u) || v > 0x10FFFFu ||
        (v >= 0xD800u && v <= 0xDFFFu))
        return 0;
    *cp = v;
    return n;
}

static int hidden_or_control(rnet_u32 c)
{
    return c < 0x20u || (c >= 0x7Fu && c <= 0x9Fu) || c == 0xADu ||
           c == 0x34Fu || c == 0x61Cu || c == 0x115Fu || c == 0x1160u ||
           c == 0x180Eu || (c >= 0x200Bu && c <= 0x200Fu) ||
           (c >= 0x2028u && c <= 0x202Eu) || (c >= 0x2060u && c <= 0x206Fu) ||
           c == 0x3164u || c == 0xFEFFu || c == 0xFFA0u ||
           (c >= 0xFFF0u && c <= 0xFFFBu) || (c & 0xFFFEu) == 0xFFFEu ||
           (c >= 0xE0000u && c <= 0xE0FFFu);
}

static int combining(rnet_u32 c)
{
    return (c >= 0x300u && c <= 0x36Fu) || (c >= 0x483u && c <= 0x489u) ||
           (c >= 0x1AB0u && c <= 0x1AFFu) || (c >= 0x1DC0u && c <= 0x1DFFu) ||
           (c >= 0x20D0u && c <= 0x20FFu) || (c >= 0xFE20u && c <= 0xFE2Fu);
}

size_t rnet_text_clean(char *dst, size_t cap, const char *src)
{
    const unsigned char *in = (const unsigned char *)src;
    size_t o = 0;
    int marks = 0;
    if (!dst || cap == 0)
        return 0;
    while (in && *in) {
        rnet_u32 cp = 0;
        size_t n = utf8_read(in, &cp);
        if (n == 0) {
            if (o + 1 >= cap)
                break;
            dst[o++] = '?';
            marks = 0;
            ++in;
            continue;
        }
        if (cp == '\n' || cp == '\r' || cp == '\t') {
            if (o + 1 >= cap)
                break;
            dst[o++] = ' ';
            marks = 0;
            ++in;
            continue;
        }
        if (hidden_or_control(cp)) {
            in += n;
            continue;
        }
        marks = combining(cp) ? marks + 1 : 0;
        if (marks > 2) {
            in += n;
            continue;
        }
        if (o + n >= cap)
            break;
        memmove(dst + o, in, n); /* the output never passes the input */
        o += n;
        in += n;
    }
    dst[o] = '\0';
    return o;
}

void rnet_text_clean_name(char *dst, size_t cap, const char *src,
                          const char *fallback)
{
    size_t n, lead = 0;
    if (!dst || cap == 0)
        return;
    n = rnet_text_clean(dst, cap, src);
    while (n > 0 && dst[n - 1] == ' ')
        dst[--n] = '\0';
    while (dst[lead] == ' ')
        ++lead;
    if (lead)
        memmove(dst, dst + lead, n - lead + 1);
    if (!dst[0] && fallback)
        (void)rnet_text_clean(dst, cap, fallback);
}

rnet_u32 rnet_random_session_id(void)
{
    rnet_u32 id = 0;
    int tries;
    for (tries = 0; tries < 8 && id == 0; ++tries)
        if (rnet_os_random_bytes(&id, sizeof(id)) != 0)
            id = 0;
    if (id == 0) /* no system generator: still unique per start */
        id = (rnet_u32)(rnet_os_wall_ms() * 2654435761u) ^
             (rnet_u32)rnet_os_monotonic_ms();
    return id ? id : 1u;
}
