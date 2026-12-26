#include "json.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

static void skip_space(json_t *j)
{
    while (j->p < j->end && (*j->p == ' ' || *j->p == '\t' || *j->p == '\r' || *j->p == '\n')) j->p++;
}

bool json_take(json_t *j, char c)
{
    skip_space(j);
    if (j->p >= j->end || *j->p != c) return false;
    j->p++;
    return true;
}

static bool parse_hex4(json_t *j, uint32_t *value)
{
    if (j->end - j->p < 4) return false;
    *value = 0;
    for (int i = 0; i < 4; i++) {
        char c = *j->p++;
        uint32_t digit;
        if (c >= '0' && c <= '9') digit = (uint32_t)(c - '0');
        else if (c >= 'a' && c <= 'f') digit = (uint32_t)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') digit = (uint32_t)(c - 'A' + 10);
        else return false;
        *value = *value * 16 + digit;
    }
    return true;
}

static size_t encode_utf8(uint32_t c, char out[4])
{
    if (c < 0x80) {
        out[0] = (char)c;
        return 1;
    }
    if (c < 0x800) {
        out[0] = (char)(0xC0 | (c >> 6));
        out[1] = (char)(0x80 | (c & 0x3F));
        return 2;
    }
    if (c < 0x10000) {
        out[0] = (char)(0xE0 | (c >> 12));
        out[1] = (char)(0x80 | ((c >> 6) & 0x3F));
        out[2] = (char)(0x80 | (c & 0x3F));
        return 3;
    }
    out[0] = (char)(0xF0 | (c >> 18));
    out[1] = (char)(0x80 | ((c >> 12) & 0x3F));
    out[2] = (char)(0x80 | ((c >> 6) & 0x3F));
    out[3] = (char)(0x80 | (c & 0x3F));
    return 4;
}

bool json_string(json_t *j, char *out, size_t size)
{
    size_t used = 0;
    bool full = false;
    if (!json_take(j, '"')) return false;
    while (j->p < j->end) {
        char bytes[4];
        size_t n = 1;
        unsigned char c = (unsigned char)*j->p++;
        if (c == '"') {
            out[used] = '\0';
            return true;
        }
        if (c < 0x20) return false;
        if (c == '\\') {
            uint32_t code;
            if (j->p >= j->end) return false;
            switch (*j->p++) {
                case '"': code = '"'; break;
                case '\\': code = '\\'; break;
                case '/': code = '/'; break;
                case 'b': case 'f': case 'n': case 'r': case 't': code = ' '; break;
                case 'u':
                    if (!parse_hex4(j, &code)) return false;
                    if (code >= 0xD800 && code < 0xDC00) {
                        uint32_t low;
                        if (j->end - j->p < 6 || j->p[0] != '\\' || j->p[1] != 'u') return false;
                        j->p += 2;
                        if (!parse_hex4(j, &low) || low < 0xDC00 || low > 0xDFFF) return false;
                        code = 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00);
                    } else if (code >= 0xDC00 && code < 0xE000) {
                        return false;
                    }
                    if (code < 0x20) code = ' ';
                    break;
                default: return false;
            }
            n = encode_utf8(code, bytes);
        } else {
            bytes[0] = (char)c;
            if (c >= 0x80) {
                size_t length = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : 2;
                if (c < 0xC2 || c > 0xF4) return false;
                for (; n < length; n++) {
                    if (j->p >= j->end || ((unsigned char)*j->p & 0xC0) != 0x80) return false;
                    bytes[n] = *j->p++;
                }
            }
        }
        if (!full && used + n < size) {
            memcpy(out + used, bytes, n);
            used += n;
        } else {
            full = true;
        }
    }
    return false;
}

static bool skip_value(json_t *j, int depth)
{
    char ignored[8];
    skip_space(j);
    if (j->p >= j->end || depth > 8) return false;
    if (*j->p == '"') return json_string(j, ignored, sizeof(ignored));
    if (*j->p == '{' || *j->p == '[') {
        bool object = *j->p++ == '{';
        char close = object ? '}' : ']';
        if (json_take(j, close)) return true;
        do {
            if (object && (!json_string(j, ignored, sizeof(ignored)) || !json_take(j, ':'))) return false;
            if (!skip_value(j, depth + 1)) return false;
        } while (json_take(j, ','));
        return json_take(j, close);
    }
    const char *start = j->p;
    while (j->p < j->end && (strchr("+-.", *j->p) != NULL || (*j->p >= '0' && *j->p <= '9') ||
                             (*j->p >= 'a' && *j->p <= 'z') || *j->p == 'E')) {
        if (*j->p == '\0') return false;
        j->p++;
    }
    return j->p > start;
}

bool json_skip(json_t *j)
{
    return skip_value(j, 0);
}

bool json_bool(json_t *j, bool *value)
{
    skip_space(j);
    size_t left = (size_t)(j->end - j->p);
    if (left >= 4 && memcmp(j->p, "true", 4) == 0) {
        *value = true;
        j->p += 4;
        return true;
    }
    if (left >= 5 && memcmp(j->p, "false", 5) == 0) {
        *value = false;
        j->p += 5;
        return true;
    }
    return false;
}

bool json_number(json_t *j, double *value)
{
    char digits[40];
    size_t n = 0;
    skip_space(j);
    if (j->p >= j->end || (*j->p != '-' && (*j->p < '0' || *j->p > '9'))) return false;
    while (j->p + n < j->end && j->p[n] != '\0' && strchr("0123456789+-.eE", j->p[n]) != NULL) {
        if (n + 1 == sizeof(digits)) return false;
        digits[n] = j->p[n];
        n++;
    }
    digits[n] = '\0';
    char *end;
    double number = strtod(digits, &end);
    if (end != digits + n) return false;
    *value = number;
    j->p += n;
    return true;
}

bool json_at_end(json_t *j)
{
    skip_space(j);
    return j->p == j->end;
}
