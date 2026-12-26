/* A minimal JSON reader for untrusted input: no heap, bounded depth.
 *
 * Every function returns false on malformed or truncated input. */
#ifndef JSON_H
#define JSON_H

#include <stdbool.h>
#include <stddef.h>

typedef struct {
    const char *p;
    const char *end;
} json_t;

/* Skips spaces, then takes c if it is next. */
bool json_take(json_t *j, char c);
/* Text that does not fit is cut at a character boundary. */
bool json_string(json_t *j, char *out, size_t size);
bool json_bool(json_t *j, bool *value);
/* Takes nothing if the next value is not a number. */
bool json_number(json_t *j, double *value);
bool json_skip(json_t *j);
/* True when only spaces are left. */
bool json_at_end(json_t *j);

#endif
