#include "slime.h"

#include <string.h>

/* Fails to compile where double is not 64 bits (for example on some AVR
 * toolchains) or float is not 32 bits. */
typedef char slime_check_float[sizeof(float) == 4 ? 1 : -1];
typedef char slime_check_double[sizeof(double) == 8 ? 1 : -1];

#define CRC_FLAG 0x10u
#define CRC_SIZE 4u
#define MAX_FIELD 8u

/* Depth to use for skipping values that have already been validated. */
#define VALIDATED (SLIME_MAX_DEPTH + 1u)

static uint64_t read_uint(const uint8_t *p, unsigned size)
{
    uint64_t v = 0;
    while (size-- > 0) v = v << 8 | *p++;
    return v;
}

static void write_uint(uint8_t *p, uint64_t v, unsigned size)
{
    while (size-- > 0) {
        p[size] = (uint8_t)v;
        v >>= 8;
    }
}

/* Size of the types without a length, or -1. */
static int fixed_size(slime_type t)
{
    switch (t) {
    case SLIME_NULL: return 0;
    case SLIME_BOOL:
    case SLIME_INT8: return 1;
    case SLIME_INT16: return 2;
    case SLIME_INT32:
    case SLIME_FLOAT: return 4;
    case SLIME_INT64:
    case SLIME_DOUBLE: return 8;
    default: return -1;
    }
}

/* Size of the length of binary and text types, or 0. */
static unsigned length_size(slime_type t)
{
    switch (t) {
    case SLIME_SHORT_BINARY:
    case SLIME_SHORT_TEXT: return 1;
    case SLIME_MEDIUM_BINARY:
    case SLIME_MEDIUM_TEXT: return 2;
    case SLIME_LONG_BINARY:
    case SLIME_LONG_TEXT: return 4;
    default: return 0;
    }
}

static bool is_text(slime_type t)
{
    return t == SLIME_SHORT_TEXT || t == SLIME_MEDIUM_TEXT || t == SLIME_LONG_TEXT;
}

uint32_t slime_crc32(const uint8_t *data, size_t len)
{
    /* One entry per nibble: 64 bytes instead of the usual 1024. */
    static const uint32_t table[16] = {
        0x00000000, 0x1DB71064, 0x3B6E20C8, 0x26D930AC,
        0x76DC4190, 0x6B6B51F4, 0x4DB26158, 0x5005713C,
        0xEDB88320, 0xF00F9344, 0xD6D6A3E8, 0xCB61B38C,
        0x9B64C2B0, 0x86D3D2D4, 0xA00AE278, 0xBDBDF21C};
    uint32_t crc = 0xFFFFFFFFu;
    while (len-- > 0) {
        crc ^= *data++;
        crc = crc >> 4 ^ table[crc & 0xF];
        crc = crc >> 4 ^ table[crc & 0xF];
    }
    return ~crc;
}

static bool valid_utf8(const uint8_t *p, size_t len)
{
    const uint8_t *end = p + len;
    while (p < end) {
        uint8_t c = *p++;
        uint8_t lo = 0x80, hi = 0xBF; /* range of the second byte */
        unsigned more;
        if (c < 0x80) continue;
        if (c >= 0xC2 && c <= 0xDF) {
            more = 1;
        } else if (c >= 0xE0 && c <= 0xEF) {
            more = 2;
            if (c == 0xE0) lo = 0xA0; /* overlong */
            if (c == 0xED) hi = 0x9F; /* surrogates */
        } else if (c >= 0xF0 && c <= 0xF4) {
            more = 3;
            if (c == 0xF0) lo = 0x90; /* overlong */
            if (c == 0xF4) hi = 0x8F; /* above U+10FFFF */
        } else {
            return false;
        }
        if ((size_t)(end - p) < more) return false;
        while (more-- > 0) {
            if (*p < lo || *p > hi) return false;
            p++;
            lo = 0x80;
            hi = 0xBF;
        }
    }
    return true;
}

/* ---- Decoding ---------------------------------------------------------- */

static slime_error read_value(const uint8_t **pos, const uint8_t *end,
                              slime_type type, unsigned depth, slime_value *v);

/* Reads the parameter at *pos. With start not NULL it is validated, also
 * checking that its ID is not used by the parameters between start and *pos;
 * with start NULL it must have already been validated. */
static slime_error read_param(const uint8_t **pos, const uint8_t *end,
                              unsigned depth, const uint8_t *start, slime_value *v)
{
    const uint8_t *p = *pos;
    uint16_t key, id;
    slime_error err;

    if (end - p < 2) return SLIME_ERR_PAYLOAD;
    key = (uint16_t)read_uint(p, 2);
    id = key & SLIME_MAX_PARAM_ID;
    if (start != NULL) {
        slime_value other;
        while (start < p) {
            (void)read_param(&start, p, depth, NULL, &other);
            if (other.id == id) return SLIME_ERR_DUPLICATE;
        }
    }
    p += 2;
    err = read_value(&p, end, (slime_type)(key >> 12), start != NULL ? depth : VALIDATED, v);
    v->id = id;
    *pos = p;
    return err;
}

/* Reads the value at *pos, validating it unless depth is VALIDATED. */
static slime_error read_value(const uint8_t **pos, const uint8_t *end,
                              slime_type type, unsigned depth, slime_value *v)
{
    const uint8_t *p = *pos;
    bool check = depth != VALIDATED;
    int fixed = fixed_size(type);
    unsigned size = length_size(type);
    slime_error err = SLIME_OK;

    memset(v, 0, sizeof *v);
    v->type = type;

    if (fixed >= 0) {
        if (end - p < fixed) return SLIME_ERR_PAYLOAD;
        v->bits = read_uint(p, (unsigned)fixed);
        *pos = p + fixed;
        return type == SLIME_BOOL && v->bits > 1 ? SLIME_ERR_BOOL : SLIME_OK;
    }

    if (size > 0) {
        if ((size_t)(end - p) < size) return SLIME_ERR_PAYLOAD;
        v->len = (uint32_t)read_uint(p, size);
        p += size;
        if ((size_t)(end - p) < v->len) return SLIME_ERR_PAYLOAD;
        v->data = p;
        *pos = p + v->len;
        return check && is_text(type) && !valid_utf8(p, v->len) ? SLIME_ERR_UTF8 : SLIME_OK;
    }

    if (end - p < 2) return SLIME_ERR_PAYLOAD;
    v->count = (uint16_t)read_uint(p, 2);
    p += 2;
    if (check && ++depth > SLIME_MAX_DEPTH) return SLIME_ERR_LIMIT;
    v->data = p;
    if (type == SLIME_ARRAY) {
        v->elem = (slime_type)(v->count >> 12);
        v->count &= 0xFFF;
    }
    /* The elements of an array of nulls occupy no bytes. */
    if (type == SLIME_MAP || v->elem != SLIME_NULL) {
        uint16_t i;
        slime_value child;
        for (i = 0; i < v->count && err == SLIME_OK; i++) {
            if (type == SLIME_MAP)
                err = read_param(&p, end, depth, check ? v->data : NULL, &child);
            else
                err = read_value(&p, end, v->elem, depth, &child);
        }
    }
    v->len = (uint32_t)(p - v->data);
    *pos = p;
    return err;
}

static slime_error validate_payload(const uint8_t *payload, size_t len)
{
    const uint8_t *p = payload, *end = payload + len;
    slime_error err = SLIME_OK;
    slime_value v;
    while (p < end && err == SLIME_OK) err = read_param(&p, end, 0, payload, &v);
    return err;
}

slime_error slime_frame_size(const uint8_t *buf, size_t len, uint64_t *size)
{
    unsigned id_len, schema_len;
    if (len < SLIME_PREFIX_SIZE) return SLIME_ERR_TRUNCATED;
    if (buf[0] >> 5 != SLIME_VERSION) return SLIME_ERR_VERSION;
    id_len = buf[1] >> 4;
    schema_len = buf[1] & 0xF;
    if (id_len > MAX_FIELD || schema_len > MAX_FIELD) return SLIME_ERR_LENGTH;
    *size = SLIME_PREFIX_SIZE + (uint64_t)id_len + schema_len + read_uint(buf + 2, 4) +
            (buf[0] & CRC_FLAG ? CRC_SIZE : 0);
    return SLIME_OK;
}

slime_error slime_decode(const uint8_t *buf, size_t len, slime_message *msg)
{
    uint64_t size;
    slime_error err = slime_frame_size(buf, len, &size);
    if (err != SLIME_OK) return err;
    if (read_uint(buf + 2, 4) > (uint64_t)SLIME_MAX_PAYLOAD) return SLIME_ERR_LIMIT;
    if (len < size) return SLIME_ERR_TRUNCATED;
    if (len > size) return SLIME_ERR_TRAILING;

    msg->type = (slime_message_type)(buf[0] & 0xF);
    msg->crc = (buf[0] & CRC_FLAG) != 0;
    msg->id_len = buf[1] >> 4;
    msg->schema_len = buf[1] & 0xF;
    msg->id = buf + SLIME_PREFIX_SIZE;
    msg->schema = msg->id + msg->id_len;
    msg->payload = msg->schema + msg->schema_len;
    msg->payload_len = (uint32_t)read_uint(buf + 2, 4);

    if (msg->crc && slime_crc32(buf, len - CRC_SIZE) != read_uint(buf + len - CRC_SIZE, 4))
        return SLIME_ERR_CRC;
    return validate_payload(msg->payload, msg->payload_len);
}

slime_iter slime_params(const slime_message *msg)
{
    slime_iter it;
    memset(&it, 0, sizeof it);
    it.pos = msg->payload;
    it.end = msg->payload + msg->payload_len;
    return it;
}

slime_error slime_check(const slime_message *msg)
{
    slime_iter it;
    slime_value value;

    if (msg->type > SLIME_MSG_SERVER_ERROR) return SLIME_ERR_USAGE;
    if (msg->type != SLIME_MSG_GENERIC && msg->type != SLIME_MSG_EVENT && msg->id_len == 0)
        return SLIME_ERR_MISSING_ID;
    if (msg->type >= SLIME_MSG_GET && msg->type <= SLIME_MSG_EVENT && msg->schema_len == 0)
        return SLIME_ERR_MISSING_SCHEMA;
    if (msg->type >= SLIME_MSG_INVALID_REQUEST && msg->schema_len != 0)
        return SLIME_ERR_UNEXPECTED_SCHEMA;
    if (msg->type == SLIME_MSG_ACCEPTED && msg->payload_len != 0)
        return SLIME_ERR_UNEXPECTED_PAYLOAD;
    if (msg->type >= SLIME_MSG_INVALID_REQUEST) {
        it = slime_params(msg);
        while (slime_next(&it, &value)) {
            if ((value.id == 1 && value.type != SLIME_INT16) ||
                (value.id == 2 && !is_text(value.type)))
                return SLIME_ERR_ERROR_PAYLOAD;
        }
    }
    return SLIME_OK;
}

slime_iter slime_elements(const slime_value *value)
{
    slime_iter it;
    memset(&it, 0, sizeof it);
    if (value->type == SLIME_ARRAY || value->type == SLIME_MAP) {
        it.pos = value->data;
        it.end = value->data + value->len;
        it.is_array = value->type == SLIME_ARRAY;
        it.elem = value->elem;
        it.remaining = value->count;
    }
    return it;
}

bool slime_next(slime_iter *it, slime_value *value)
{
    if (it->is_array) {
        if (it->remaining == 0) return false;
        it->remaining--;
        return read_value(&it->pos, it->end, it->elem, VALIDATED, value) == SLIME_OK;
    }
    if (it->pos == it->end) return false;
    return read_param(&it->pos, it->end, 0, NULL, value) == SLIME_OK;
}

bool slime_find(const slime_message *msg, uint16_t id, slime_value *value)
{
    slime_iter it = slime_params(msg);
    while (slime_next(&it, value))
        if (value->id == id) return true;
    return false;
}

int64_t slime_int(const slime_value *value)
{
    uint64_t sign;
    if (value->type < SLIME_INT8 || value->type > SLIME_INT64) return 0;
    sign = (uint64_t)1 << (8 * fixed_size(value->type) - 1);
    if ((value->bits & sign) == 0) return (int64_t)value->bits;
    /* Extends the sign without relying on implementation-defined casts. */
    return -(int64_t)(sign - 1 - (value->bits & (sign - 1))) - 1;
}

float slime_float(const slime_value *value)
{
    uint32_t bits = (uint32_t)value->bits;
    float v = 0;
    if (value->type == SLIME_FLOAT) memcpy(&v, &bits, sizeof v);
    return v;
}

double slime_double(const slime_value *value)
{
    double v = 0;
    if (value->type == SLIME_DOUBLE) memcpy(&v, &value->bits, sizeof v);
    return v;
}

/* ---- Encoding ---------------------------------------------------------- */

static void fail(slime_writer *w, slime_error err)
{
    if (w->error == SLIME_OK) w->error = err;
}

/* Reserves size bytes, or returns NULL. */
static uint8_t *reserve(slime_writer *w, size_t size)
{
    uint8_t *p;
    if (w->error != SLIME_OK) return NULL;
    if (w->cap - w->len < size) {
        fail(w, SLIME_ERR_BUFFER);
        return NULL;
    }
    p = w->buf + w->len;
    w->len += size;
    return p;
}

static void put_raw(slime_writer *w, const void *data, size_t len)
{
    uint8_t *p = reserve(w, len);
    if (p != NULL && len > 0) memcpy(p, data, len);
}

static void put_uint(slime_writer *w, uint64_t v, unsigned size)
{
    uint8_t *p = reserve(w, size);
    if (p != NULL) write_uint(p, v, size);
}

/* Starts a value: checks its context, counts it and writes its key. */
static void put_key(slime_writer *w, uint16_t id, slime_type type)
{
    if (w->error != SLIME_OK) return;
    if (w->depth > 0) {
        unsigned top = w->depth - 1u;
        uint16_t max = w->stack[top].is_array ? 0xFFF : 0xFFFF;
        if (w->stack[top].count == max) {
            fail(w, SLIME_ERR_USAGE);
            return;
        }
        w->stack[top].count++;
        if (w->stack[top].is_array) {
            if (id != SLIME_ELEMENT || type != (slime_type)w->stack[top].elem)
                fail(w, SLIME_ERR_USAGE);
            return;
        }
    }
    if (id > SLIME_MAX_PARAM_ID) {
        fail(w, SLIME_ERR_USAGE);
        return;
    }
    put_uint(w, (uint64_t)type << 12 | id, 2);
}

void slime_begin(slime_writer *w, uint8_t *buf, size_t cap,
                 slime_message_type type, bool crc,
                 const uint8_t *id, uint8_t id_len,
                 const uint8_t *schema, uint8_t schema_len)
{
    memset(w, 0, sizeof *w);
    w->buf = buf;
    w->cap = cap;
    if (id_len > MAX_FIELD || schema_len > MAX_FIELD) fail(w, SLIME_ERR_LENGTH);
    if ((unsigned)type > 0xF) fail(w, SLIME_ERR_USAGE);
    put_uint(w, SLIME_VERSION << 5 | (crc ? CRC_FLAG : 0) | (unsigned)type, 1);
    put_uint(w, (unsigned)id_len << 4 | schema_len, 1);
    put_uint(w, 0, 4);
    put_raw(w, id, id_len);
    put_raw(w, schema, schema_len);
    w->payload = w->len;
}

void slime_put_null(slime_writer *w, uint16_t id) { put_key(w, id, SLIME_NULL); }

void slime_put_bool(slime_writer *w, uint16_t id, bool v)
{
    put_key(w, id, SLIME_BOOL);
    put_uint(w, v ? 1 : 0, 1);
}

void slime_put_int8(slime_writer *w, uint16_t id, int8_t v)
{
    put_key(w, id, SLIME_INT8);
    put_uint(w, (uint64_t)v, 1);
}

void slime_put_int16(slime_writer *w, uint16_t id, int16_t v)
{
    put_key(w, id, SLIME_INT16);
    put_uint(w, (uint64_t)v, 2);
}

void slime_put_int32(slime_writer *w, uint16_t id, int32_t v)
{
    put_key(w, id, SLIME_INT32);
    put_uint(w, (uint64_t)v, 4);
}

void slime_put_int64(slime_writer *w, uint16_t id, int64_t v)
{
    put_key(w, id, SLIME_INT64);
    put_uint(w, (uint64_t)v, 8);
}

void slime_put_float(slime_writer *w, uint16_t id, float v)
{
    uint32_t bits;
    memcpy(&bits, &v, sizeof bits);
    put_key(w, id, SLIME_FLOAT);
    put_uint(w, bits, 4);
}

void slime_put_double(slime_writer *w, uint16_t id, double v)
{
    uint64_t bits;
    memcpy(&bits, &v, sizeof bits);
    put_key(w, id, SLIME_DOUBLE);
    put_uint(w, bits, 8);
}

void slime_put_bytes(slime_writer *w, uint16_t id, slime_type type,
                     const void *data, size_t len)
{
    unsigned size = length_size(type);
    if (size == 0 || (uint64_t)len >= (uint64_t)1 << (8 * size)) {
        fail(w, SLIME_ERR_USAGE);
        return;
    }
    put_key(w, id, type);
    put_uint(w, len, size);
    put_raw(w, data, len);
}

/* Type of a text or binary value: the one of the array, or the shortest. */
static slime_type pick_type(const slime_writer *w, size_t len,
                            slime_type short_, slime_type medium, slime_type long_)
{
    if (w->depth > 0 && w->stack[w->depth - 1].is_array) {
        slime_type elem = (slime_type)w->stack[w->depth - 1].elem;
        if (elem == short_ || elem == medium || elem == long_) return elem;
    }
    return len <= 0xFF ? short_ : len <= 0xFFFF ? medium : long_;
}

void slime_put_text(slime_writer *w, uint16_t id, const char *s, size_t len)
{
    slime_put_bytes(w, id, pick_type(w, len, SLIME_SHORT_TEXT, SLIME_MEDIUM_TEXT, SLIME_LONG_TEXT),
                    s, len);
}

void slime_put_binary(slime_writer *w, uint16_t id, const uint8_t *b, size_t len)
{
    slime_put_bytes(w, id,
                    pick_type(w, len, SLIME_SHORT_BINARY, SLIME_MEDIUM_BINARY, SLIME_LONG_BINARY),
                    b, len);
}

static void open_container(slime_writer *w, uint16_t id, slime_type type, slime_type elem)
{
    size_t head;
    if ((unsigned)elem > 0xF) fail(w, SLIME_ERR_USAGE);
    put_key(w, id, type);
    head = w->len;
    put_uint(w, 0, 2);
    if (w->depth == SLIME_MAX_DEPTH) fail(w, SLIME_ERR_LIMIT);
    if (w->error != SLIME_OK) return;
    w->stack[w->depth].head = head;
    w->stack[w->depth].count = 0;
    w->stack[w->depth].elem = (uint8_t)elem;
    w->stack[w->depth].is_array = type == SLIME_ARRAY;
    w->depth++;
}

void slime_begin_array(slime_writer *w, uint16_t id, slime_type elem)
{
    open_container(w, id, SLIME_ARRAY, elem);
}

void slime_begin_map(slime_writer *w, uint16_t id)
{
    open_container(w, id, SLIME_MAP, SLIME_BOOL);
}

void slime_end(slime_writer *w)
{
    unsigned head;
    if (w->error != SLIME_OK) return;
    if (w->depth == 0) {
        fail(w, SLIME_ERR_USAGE);
        return;
    }
    w->depth--;
    head = w->stack[w->depth].count;
    if (w->stack[w->depth].is_array) head |= (unsigned)w->stack[w->depth].elem << 12;
    write_uint(w->buf + w->stack[w->depth].head, head, 2);
}

slime_error slime_finish(slime_writer *w, size_t *len)
{
    uint64_t payload;
    if (w->depth != 0) fail(w, SLIME_ERR_USAGE);
    if (w->error != SLIME_OK) return w->error;
    payload = w->len - w->payload;
    if (payload > (uint64_t)SLIME_MAX_PAYLOAD) {
        fail(w, SLIME_ERR_LIMIT);
        return w->error;
    }
    write_uint(w->buf + 2, payload, 4);
    fail(w, validate_payload(w->buf + w->payload, (size_t)payload));
    if (w->buf[0] & CRC_FLAG) {
        size_t covered = w->len;
        uint8_t *p = reserve(w, CRC_SIZE);
        if (p != NULL) write_uint(p, slime_crc32(w->buf, covered), CRC_SIZE);
    }
    if (w->error == SLIME_OK) *len = w->len;
    return w->error;
}
