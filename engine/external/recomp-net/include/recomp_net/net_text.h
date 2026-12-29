#ifndef RECOMP_NET_NET_TEXT_H
#define RECOMP_NET_NET_TEXT_H

#include "recomp_net/types.h"

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Text that came from another machine, made safe to draw, log and re-send as
 * one line. Always NUL-terminated, never cut inside a UTF-8 character.
 *   - newline, carriage return and tab become one space;
 *   - other control characters (C0, DEL, C1) are dropped;
 *   - characters that reorder or hide text (bidi marks and overrides,
 *     zero-width, line/paragraph separators, tags) are dropped;
 *   - more than two combining accents in a row are dropped;
 *   - malformed UTF-8 (overlong, surrogate, stray byte) becomes '?'.
 * Returns the bytes written, without the NUL. `src` may be `dst`. */
size_t rnet_text_clean(char *dst, size_t cap, const char *src);

/* rnet_text_clean plus trimmed ends; `fallback` when nothing is left. */
void rnet_text_clean_name(char *dst, size_t cap, const char *src,
                          const char *fallback);

/* Unpredictable, never 0. For match session ids: a sender that has not been
 * told the id must not be able to guess it. */
rnet_u32 rnet_random_session_id(void);

#ifdef __cplusplus
}
#endif

#endif
