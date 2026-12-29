/* Tests of the C API. The shared vectors are verified by the Go tests, through
 * slime_tool.c. */
#include "../slime.h"

#include <stdio.h>
#include <string.h>

static int failures;
#define CHECK(cond)                                                  \
    do {                                                             \
        if (!(cond)) {                                               \
            printf("%s:%d: failed: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                              \
        }                                                            \
    } while (0)

static const uint8_t ID[] = {0x00, 0x07}, SCHEMA[] = {0x00, 0x01};
static uint8_t large_buf[100128];
static uint8_t large_data[100001];

static slime_type text_type(size_t len)
{
    return len <= 255 ? SLIME_SHORT_TEXT : len <= 65535 ? SLIME_MEDIUM_TEXT : SLIME_LONG_TEXT;
}

static slime_type binary_type(size_t len)
{
    return len <= 255 ? SLIME_SHORT_BINARY : len <= 65535 ? SLIME_MEDIUM_BINARY : SLIME_LONG_BINARY;
}

static void check_bytes_value(bool text, size_t n)
{
    slime_writer w;
    slime_message m;
    slime_value v;
    size_t written = 0;
    size_t i;

    for (i = 0; i < n; i++) large_data[i] = (uint8_t)('a' + i % 26);
    slime_begin(&w, large_buf, sizeof large_buf, SLIME_MSG_GENERIC, false, NULL, 0, NULL, 0);
    if (text) slime_put_text(&w, 1, (const char *)large_data, n);
    else slime_put_binary(&w, 1, large_data, n);
    CHECK(slime_finish(&w, &written) == SLIME_OK);
    CHECK(slime_decode(large_buf, written, &m) == SLIME_OK);
    CHECK(slime_find(&m, 1, &v));
    CHECK(v.type == (text ? text_type(n) : binary_type(n)));
    CHECK(v.len == n && (n == 0 || memcmp(v.data, large_data, n) == 0));
}

static void check_array_value(bool text, slime_type elem, size_t n, bool valid)
{
    slime_writer w;
    slime_message m;
    slime_value v, child;
    slime_iter it;
    size_t written = 0;
    size_t i;

    for (i = 0; i < n; i++) large_data[i] = (uint8_t)('a' + i % 26);
    slime_begin(&w, large_buf, sizeof large_buf, SLIME_MSG_GENERIC, false, NULL, 0, NULL, 0);
    slime_begin_array(&w, 1, elem);
    if (text) slime_put_text(&w, SLIME_ELEMENT, (const char *)large_data, n);
    else slime_put_binary(&w, SLIME_ELEMENT, large_data, n);
    slime_end(&w);
    if (!valid) {
        CHECK(slime_finish(&w, &written) == SLIME_ERR_USAGE);
        return;
    }
    CHECK(slime_finish(&w, &written) == SLIME_OK);
    CHECK(slime_decode(large_buf, written, &m) == SLIME_OK);
    CHECK(slime_find(&m, 1, &v) && v.type == SLIME_ARRAY && v.elem == elem && v.count == 1);
    it = slime_elements(&v);
    CHECK(slime_next(&it, &child));
    CHECK(child.type == elem && child.len == n);
    CHECK(n == 0 || memcmp(child.data, large_data, n) == 0);
    CHECK(!slime_next(&it, &child));
}

static slime_error write_reading(uint8_t *buf, size_t cap, size_t *len)
{
    slime_writer w;
    slime_begin(&w, buf, cap, SLIME_MSG_OK, true, ID, 2, SCHEMA, 2);
    slime_put_int16(&w, 1, 42);
    slime_put_text(&w, 2, "roof", 4);
    slime_begin_array(&w, 3, SLIME_FLOAT);
    slime_put_float(&w, SLIME_ELEMENT, 20.5f);
    slime_put_float(&w, SLIME_ELEMENT, 20.75f);
    slime_end(&w);
    slime_begin_map(&w, 4);
    slime_put_double(&w, 1, 45);
    slime_put_double(&w, 2, 9);
    slime_end(&w);
    return slime_finish(&w, len);
}

static void test_round_trip(void)
{
    uint8_t buf[128];
    size_t len = 0, cap;
    slime_message m;
    slime_value v, e;
    slime_iter it;

    CHECK(write_reading(buf, sizeof buf, &len) == SLIME_OK);
    CHECK(slime_decode(buf, len, &m) == SLIME_OK);
    CHECK(m.type == SLIME_MSG_OK && m.crc && m.id_len == 2 && memcmp(m.id, ID, 2) == 0);
    CHECK(slime_find(&m, 1, &v) && slime_int(&v) == 42);
    CHECK(slime_find(&m, 2, &v) && v.len == 4 && memcmp(v.data, "roof", 4) == 0);
    CHECK(slime_find(&m, 3, &v) && v.count == 2);
    it = slime_elements(&v);
    CHECK(slime_next(&it, &e) && slime_float(&e) == 20.5f);
    CHECK(slime_next(&it, &e) && slime_float(&e) == 20.75f);
    CHECK(!slime_next(&it, &e));
    CHECK(slime_find(&m, 4, &v));
    it = slime_elements(&v);
    CHECK(slime_next(&it, &e) && e.id == 1 && slime_double(&e) == 45);
    CHECK(slime_next(&it, &e) && e.id == 2 && slime_double(&e) == 9);
    CHECK(!slime_next(&it, &e));
    CHECK(!slime_find(&m, 5, &v));

    /* Every smaller buffer is refused without writing past its end. */
    for (cap = 0; cap < len; cap++) {
        uint8_t small[128];
        size_t n;
        memset(small, 0xEE, sizeof small);
        CHECK(write_reading(small, cap, &n) == SLIME_ERR_BUFFER);
        CHECK(small[cap] == 0xEE);
    }
}

static slime_error nested(uint8_t *buf, size_t cap, size_t *len, int depth)
{
    slime_writer w;
    int i;
    slime_begin(&w, buf, cap, SLIME_MSG_EVENT, false, NULL, 0, SCHEMA, 2);
    for (i = 0; i < depth; i++) slime_begin_map(&w, 1);
    for (i = 0; i < depth; i++) slime_end(&w);
    return slime_finish(&w, len);
}

static void test_limits(void)
{
    uint8_t buf[256], deep[256];
    size_t len, i;
    slime_message m;

    CHECK(nested(buf, sizeof buf, &len, SLIME_MAX_DEPTH) == SLIME_OK);
    CHECK(slime_decode(buf, len, &m) == SLIME_OK);
    CHECK(nested(buf, sizeof buf, &len, SLIME_MAX_DEPTH + 1) == SLIME_ERR_LIMIT);

    memset(deep, 0, sizeof deep);
    deep[0] = 0x27;
    deep[5] = 4 * (SLIME_MAX_DEPTH + 1);
    for (i = 0; i < SLIME_MAX_DEPTH + 1; i++) {
        deep[6 + 4 * i] = 0xF0;
        deep[9 + 4 * i] = i < SLIME_MAX_DEPTH;
    }
    CHECK(slime_decode(deep, 6u + deep[5], &m) == SLIME_ERR_LIMIT);

    deep[2] = 0xFF; /* payload over 4 GB - 16 MB: refused before the size */
    CHECK(slime_decode(deep, 6, &m) == SLIME_ERR_LIMIT);
}

static slime_error misuse(int which)
{
    uint8_t buf[64];
    size_t len;
    slime_writer w;
    slime_begin(&w, buf, sizeof buf, SLIME_MSG_EVENT, false, NULL, 0, SCHEMA, 2);
    switch (which) {
    case 0: slime_put_int8(&w, 4096, 1); break;
    case 1: slime_end(&w); break;
    case 2: slime_begin_map(&w, 1); break;
    case 3: slime_begin_array(&w, 1, SLIME_INT8); slime_put_int16(&w, SLIME_ELEMENT, 1); slime_end(&w); break;
    case 4: slime_begin_array(&w, 1, SLIME_INT8); slime_put_int8(&w, 1, 1); slime_end(&w); break;
    case 5: slime_put_int8(&w, 1, 1); slime_put_int8(&w, 1, 2); break;
    case 6: slime_put_text(&w, 1, "\xff", 1); break;
    case 7: slime_put_bytes(&w, 1, SLIME_INT8, "a", 1); break;
    }
    return slime_finish(&w, &len);
}

static void test_misuse(void)
{
    int i;
    for (i = 0; i < 8; i++)
        CHECK(misuse(i) == (i == 5 ? SLIME_ERR_DUPLICATE : i == 6 ? SLIME_ERR_UTF8 : SLIME_ERR_USAGE));
}

static void test_check(void)
{
    static const uint8_t id[] = {1}, schema[] = {2};
    static const uint8_t bad_error_payload[] = {0x10, 0x01, 0x01};
    slime_message m;

    memset(&m, 0, sizeof m);
    m.type = SLIME_MSG_GET;
    m.id = id;
    m.id_len = sizeof id;
    m.schema = schema;
    m.schema_len = sizeof schema;
    CHECK(slime_check(&m) == SLIME_OK);

    m.id_len = 0;
    CHECK(slime_check(&m) == SLIME_ERR_MISSING_ID);
    m.id_len = sizeof id;
    m.schema_len = 0;
    CHECK(slime_check(&m) == SLIME_ERR_MISSING_SCHEMA);

    m.type = SLIME_MSG_INVALID_REQUEST;
    m.schema_len = sizeof schema;
    CHECK(slime_check(&m) == SLIME_ERR_UNEXPECTED_SCHEMA);
    m.schema_len = 0;
    m.type = SLIME_MSG_ACCEPTED;
    m.payload = id;
    m.payload_len = 1;
    CHECK(slime_check(&m) == SLIME_ERR_UNEXPECTED_PAYLOAD);

    m.type = SLIME_MSG_INVALID_REQUEST;
    m.payload = bad_error_payload;
    m.payload_len = sizeof bad_error_payload;
    CHECK(slime_check(&m) == SLIME_ERR_ERROR_PAYLOAD);

    m.type = (slime_message_type)SLIME_MSG_SERVER_ERROR + 1;
    CHECK(slime_check(&m) == SLIME_ERR_USAGE);
}

static slime_error invalid_message_type(void)
{
    slime_writer w;
    size_t len;
    slime_begin(&w, large_buf, sizeof large_buf, (slime_message_type)16, false, NULL, 0, NULL, 0);
    return slime_finish(&w, &len);
}

static slime_error invalid_element_type(void)
{
    slime_writer w;
    size_t len;
    slime_begin(&w, large_buf, sizeof large_buf, SLIME_MSG_GENERIC, false, NULL, 0, NULL, 0);
    slime_begin_array(&w, 1, (slime_type)16);
    slime_end(&w);
    return slime_finish(&w, &len);
}

static slime_error oversized_field(bool schema)
{
    static const uint8_t field[9] = {0};
    slime_writer w;
    size_t len;
    slime_begin(&w, large_buf, sizeof large_buf, SLIME_MSG_GENERIC, false,
                schema ? NULL : field, schema ? 0 : 9,
                schema ? field : NULL, schema ? 9 : 0);
    return slime_finish(&w, &len);
}

static slime_error array_count(unsigned count)
{
    slime_writer w;
    size_t len;
    unsigned i;
    slime_begin(&w, large_buf, sizeof large_buf, SLIME_MSG_GENERIC, false, NULL, 0, NULL, 0);
    slime_begin_array(&w, 1, SLIME_NULL);
    for (i = 0; i < count; i++) slime_put_null(&w, SLIME_ELEMENT);
    slime_end(&w);
    return slime_finish(&w, &len);
}

static slime_error payload_size(size_t n)
{
    slime_writer w;
    size_t len;
    slime_begin(&w, large_buf, sizeof large_buf, SLIME_MSG_GENERIC, false, NULL, 0, NULL, 0);
    slime_put_binary(&w, 1, large_data, n);
    return slime_finish(&w, &len);
}

static void test_text_binary_lengths(void)
{
    static const size_t lengths[] = {0, 255, 256, 65535, 65536};
    size_t i;
    for (i = 0; i < sizeof lengths / sizeof lengths[0]; i++) {
        check_bytes_value(true, lengths[i]);
        check_bytes_value(false, lengths[i]);
    }
}

static void test_array_bytes(void)
{
    check_array_value(true, SLIME_SHORT_TEXT, 0, true);
    check_array_value(true, SLIME_SHORT_TEXT, 255, true);
    check_array_value(true, SLIME_MEDIUM_TEXT, 0, true);
    check_array_value(true, SLIME_MEDIUM_TEXT, 256, true);
    check_array_value(true, SLIME_LONG_TEXT, 1, true);
    check_array_value(true, SLIME_LONG_TEXT, 65536, true);
    check_array_value(false, SLIME_SHORT_BINARY, 0, true);
    check_array_value(false, SLIME_SHORT_BINARY, 255, true);
    check_array_value(false, SLIME_MEDIUM_BINARY, 0, true);
    check_array_value(false, SLIME_MEDIUM_BINARY, 256, true);
    check_array_value(false, SLIME_LONG_BINARY, 1, true);
    check_array_value(false, SLIME_LONG_BINARY, 65536, true);
    check_array_value(true, SLIME_SHORT_TEXT, 256, false);
    check_array_value(true, SLIME_SHORT_BINARY, 1, false);
}

static void test_writer_limits_and_mismatches(void)
{
    slime_writer w;
    slime_message m;
    slime_value scalar;
    slime_iter it;
    size_t len;

    CHECK(array_count(4095) == SLIME_OK);
    CHECK(array_count(4096) == SLIME_ERR_USAGE);
    CHECK(invalid_message_type() == SLIME_ERR_USAGE);
    CHECK(invalid_element_type() == SLIME_ERR_USAGE);
    CHECK(oversized_field(false) == SLIME_ERR_LENGTH);
    CHECK(oversized_field(true) == SLIME_ERR_LENGTH);

    CHECK(payload_size(99994) == SLIME_OK);
    CHECK(payload_size(99995) == SLIME_ERR_LIMIT);

    slime_begin(&w, large_buf, sizeof large_buf, SLIME_MSG_GENERIC, false, NULL, 0, NULL, 0);
    slime_put_int8(&w, 1, 7);
    CHECK(slime_finish(&w, &len) == SLIME_OK);
    CHECK(slime_decode(large_buf, len, &m) == SLIME_OK);
    CHECK(slime_find(&m, 1, &scalar));
    CHECK(slime_int(&scalar) == 7 && slime_float(&scalar) == 0.0f && slime_double(&scalar) == 0.0);
    it = slime_elements(&scalar);
    CHECK(!slime_next(&it, &scalar));

    /* slime_int() on types before and after the integers, and a text in a map. */
    slime_begin(&w, large_buf, sizeof large_buf, SLIME_MSG_GENERIC, false, NULL, 0, NULL, 0);
    slime_put_bool(&w, 1, true);
    slime_put_double(&w, 2, 7);
    slime_begin_map(&w, 3);
    slime_put_text(&w, 1, "a", 1);
    slime_end(&w);
    CHECK(slime_finish(&w, &len) == SLIME_OK);
    CHECK(slime_decode(large_buf, len, &m) == SLIME_OK);
    CHECK(slime_find(&m, 1, &scalar) && slime_int(&scalar) == 0);
    CHECK(slime_find(&m, 2, &scalar) && slime_int(&scalar) == 0);
    CHECK(slime_find(&m, 3, &scalar));
    it = slime_elements(&scalar);
    CHECK(slime_next(&it, &scalar) && scalar.type == SLIME_SHORT_TEXT && scalar.len == 1);
}

int main(void)
{
    CHECK(slime_crc32((const uint8_t *)"123456789", 9) == 0xCBF43926u);
    test_round_trip();
    test_limits();
    test_misuse();
    test_check();
    test_text_binary_lengths();
    test_array_bytes();
    test_writer_limits_and_mismatches();
    if (failures == 0) puts("ok");
    return failures != 0;
}
