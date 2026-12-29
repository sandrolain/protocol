/*
 * Used by the Go tests to compare the two implementations. For each line of
 * standard input containing a message in hexadecimal it prints either
 *     ok <message encoded again with slime_writer> <textual content> check=<name>
 * or
 *     error <name>
 */
#include "../slime.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>

static const char *const ERRORS[] = {
    "ok", "truncated", "trailing_data", "version", "length", "crc", "payload",
    "bool", "utf8", "duplicate", "limit", "buffer", "usage", "missing_id",
    "missing_schema", "unexpected_schema", "unexpected_payload", "error_payload"};
static const char *const TYPES[] = {
    "bool", "int8", "int16", "int32", "int64", "float", "double",
    "short_binary", "medium_binary", "long_binary", "short_text", "medium_text",
    "null", "long_text", "array", "map"};

static void print_hex(const uint8_t *p, size_t n)
{
    while (n-- > 0) printf("%02x", *p++);
}

static void dump(slime_iter it, bool array)
{
    slime_value v;
    while (slime_next(&it, &v)) {
        if (!array) printf("%u:", v.id);
        printf("%s", TYPES[v.type]);
        switch (v.type) {
        case SLIME_NULL: break;
        case SLIME_BOOL: printf("=%" PRIu64, v.bits); break;
        case SLIME_INT8:
        case SLIME_INT16:
        case SLIME_INT32:
        case SLIME_INT64: printf("=%" PRId64, slime_int(&v)); break;
        case SLIME_FLOAT:
        case SLIME_DOUBLE: printf("=%" PRIx64, v.bits); break;
        case SLIME_ARRAY:
        case SLIME_MAP:
            if (v.type == SLIME_ARRAY) printf("<%s>", TYPES[v.elem]);
            printf("*%u[", v.count);
            dump(slime_elements(&v), v.type == SLIME_ARRAY);
            printf("]");
            break;
        default:
            printf("=");
            print_hex(v.data, v.len);
        }
        printf(",");
    }
}

static void copy(slime_writer *w, slime_iter it, bool array)
{
    slime_value v;
    while (slime_next(&it, &v)) {
        uint16_t id = array ? SLIME_ELEMENT : v.id;
        switch (v.type) {
        case SLIME_NULL: slime_put_null(w, id); break;
        case SLIME_BOOL: slime_put_bool(w, id, v.bits != 0); break;
        case SLIME_INT8: slime_put_int8(w, id, (int8_t)slime_int(&v)); break;
        case SLIME_INT16: slime_put_int16(w, id, (int16_t)slime_int(&v)); break;
        case SLIME_INT32: slime_put_int32(w, id, (int32_t)slime_int(&v)); break;
        case SLIME_INT64: slime_put_int64(w, id, slime_int(&v)); break;
        case SLIME_FLOAT: slime_put_float(w, id, slime_float(&v)); break;
        case SLIME_DOUBLE: slime_put_double(w, id, slime_double(&v)); break;
        case SLIME_ARRAY:
            slime_begin_array(w, id, v.elem);
            copy(w, slime_elements(&v), true);
            slime_end(w);
            break;
        case SLIME_MAP:
            slime_begin_map(w, id);
            copy(w, slime_elements(&v), false);
            slime_end(w);
            break;
        default: slime_put_bytes(w, id, v.type, v.data, v.len);
        }
    }
}

int main(void)
{
    static char line[1 << 20];
    while (fgets(line, sizeof line, stdin) != NULL) {
        size_t n = 0, out_len;
        /* Exact allocations, so that the sanitizer detects any overrun. */
        while (line[2 * n] != '\n' && line[2 * n] != '\0') n++;
        uint8_t *buf = malloc(n > 0 ? n : 1), *out = malloc(n > 0 ? n : 1);
        slime_message m;
        slime_writer w;
        slime_error err;
        if (buf == NULL || out == NULL) return 1;
        for (size_t i = 0; i < n; i++) {
            char byte[3] = {line[2 * i], line[2 * i + 1], 0};
            buf[i] = (uint8_t)strtoul(byte, NULL, 16);
        }
        err = slime_decode(buf, n, &m);
        if (err == SLIME_OK) {
            slime_begin(&w, out, n, m.type, m.crc, m.id, m.id_len, m.schema, m.schema_len);
            copy(&w, slime_params(&m), false);
            err = slime_finish(&w, &out_len);
        }
        if (err != SLIME_OK) {
            printf("error %s\n", ERRORS[err]);
        } else {
            printf("ok ");
            print_hex(out, out_len);
            printf(" type=%d,crc=%d,id=", (int)m.type, m.crc);
            print_hex(m.id, m.id_len);
            printf(",schema=");
            print_hex(m.schema, m.schema_len);
            printf(",");
            dump(slime_params(&m), false);
            printf(" check=%s", ERRORS[slime_check(&m)]);
            printf("\n");
        }
        free(buf);
        free(out);
    }
    return 0;
}
