/*
 * SLiMe (Structured Lightweight Message Protocol) message encoding and
 * decoding. C99, no dynamic allocation.
 *
 * Only the message format and optional exchange-rule checks are handled:
 * transport and subscriptions are left to the application.
 */
#ifndef SLIME_H
#define SLIME_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SLIME_VERSION 1
#define SLIME_PREFIX_SIZE 6 /* bytes needed by slime_frame_size() */
#define SLIME_MAX_PARAM_ID 4095

/* Maximum nesting of arrays and maps. The protocol requires at least 4. */
#ifndef SLIME_MAX_DEPTH
#define SLIME_MAX_DEPTH 8
#endif

/* Maximum payload accepted, in bytes. The protocol requires at least 1024.
 * Duplicate detection uses no memory, but its time grows with the number of
 * parameters multiplied by the payload size: keep this as low as possible. */
#ifndef SLIME_MAX_PAYLOAD
#define SLIME_MAX_PAYLOAD 65535
#endif

typedef enum {
    SLIME_OK = 0,
    SLIME_ERR_TRUNCATED, /* message shorter than its calculated size */
    SLIME_ERR_TRAILING,  /* message longer than its calculated size */
    SLIME_ERR_VERSION,   /* unsupported version */
    SLIME_ERR_LENGTH,    /* ID or schema longer than 8 bytes */
    SLIME_ERR_CRC,       /* CRC mismatch */
    SLIME_ERR_PAYLOAD,   /* parameter exceeding the payload */
    SLIME_ERR_BOOL,      /* invalid bool value */
    SLIME_ERR_UTF8,      /* text is not valid UTF-8 */
    SLIME_ERR_DUPLICATE, /* duplicate parameter ID */
    SLIME_ERR_LIMIT,     /* implementation limit exceeded */
    SLIME_ERR_BUFFER,    /* output buffer too small */
    SLIME_ERR_USAGE,     /* writer functions used incorrectly */
    /* Returned only by slime_check(). */
    SLIME_ERR_MISSING_ID,         /* message ID missing */
    SLIME_ERR_MISSING_SCHEMA,     /* schema missing in a request */
    SLIME_ERR_UNEXPECTED_SCHEMA,  /* schema present in an error response */
    SLIME_ERR_UNEXPECTED_PAYLOAD, /* payload present in an ACCEPTED response */
    SLIME_ERR_ERROR_PAYLOAD       /* invalid standard error payload */
} slime_error;

typedef enum {
    SLIME_MSG_GENERIC = 0,
    SLIME_MSG_GET,
    SLIME_MSG_POST,
    SLIME_MSG_PUT,
    SLIME_MSG_DELETE,
    SLIME_MSG_SUBSCRIBE,
    SLIME_MSG_UNSUBSCRIBE,
    SLIME_MSG_EVENT,
    SLIME_MSG_OK,
    SLIME_MSG_ACCEPTED,
    SLIME_MSG_INVALID_REQUEST,
    SLIME_MSG_UNAUTHORIZED,
    SLIME_MSG_FORBIDDEN,
    SLIME_MSG_NOT_FOUND,
    SLIME_MSG_TIMEOUT,
    SLIME_MSG_SERVER_ERROR
} slime_message_type;

typedef enum {
    SLIME_BOOL = 0,
    SLIME_INT8,
    SLIME_INT16,
    SLIME_INT32,
    SLIME_INT64,
    SLIME_FLOAT,
    SLIME_DOUBLE,
    SLIME_SHORT_BINARY,
    SLIME_MEDIUM_BINARY,
    SLIME_LONG_BINARY,
    SLIME_SHORT_TEXT,
    SLIME_MEDIUM_TEXT,
    SLIME_NULL,
    SLIME_LONG_TEXT,
    SLIME_ARRAY,
    SLIME_MAP
} slime_type;

/* ---- Decoding ---------------------------------------------------------- */

/* A decoded message. The pointers refer to the decoded buffer. */
typedef struct {
    slime_message_type type;
    bool crc;
    uint8_t id_len;
    uint8_t schema_len;
    const uint8_t *id;
    const uint8_t *schema;
    const uint8_t *payload;
    uint32_t payload_len;
} slime_message;

/* A value read by slime_next(). */
typedef struct {
    slime_type type;
    uint16_t id;         /* parameter ID; 0 for the elements of an array */
    uint64_t bits;       /* raw bits of bool, integers and floating point */
    const uint8_t *data; /* content of binary and text (not terminated by 0),
                            encoded elements of array and map */
    uint32_t len;        /* length of data in bytes */
    slime_type elem;     /* type of the elements of an array */
    uint16_t count;      /* number of elements of an array or map */
} slime_value;

/* Iterator over the parameters of a payload or map, or the elements of an
 * array. */
typedef struct {
    const uint8_t *pos;
    const uint8_t *end;
    uint16_t remaining; /* array elements still to be read */
    slime_type elem;
    bool is_array;
} slime_iter;

/* Calculates the total size of the message starting with the given bytes, at
 * least SLIME_PREFIX_SIZE. On stream transports it tells how much to read. */
slime_error slime_frame_size(const uint8_t *buf, size_t len, uint64_t *size);

/* Decodes and fully validates exactly one message. */
slime_error slime_decode(const uint8_t *buf, size_t len, slime_message *msg);

/* Checks exchange rules on a message accepted by slime_decode(). Neither
 * slime_decode() nor slime_finish() calls this optional check. */
slime_error slime_check(const slime_message *msg);

/* Iterates over the parameters of a message accepted by slime_decode(). */
slime_iter slime_params(const slime_message *msg);

/* Iterates over an array or map read by slime_next(); for other types the
 * iterator is empty. */
slime_iter slime_elements(const slime_value *value);

/* Reads the next value; returns false at the end. */
bool slime_next(slime_iter *it, slime_value *value);

/* Finds a parameter of a message by ID. */
bool slime_find(const slime_message *msg, uint16_t id, slime_value *value);

/* Value of any integer type, 0 for other types. */
int64_t slime_int(const slime_value *value);
/* Value of a float, 0 for other types. */
float slime_float(const slime_value *value);
/* Value of a double, 0 for other types. */
double slime_double(const slime_value *value);

/* ---- Encoding ---------------------------------------------------------- */

/* Parameter ID to use for the elements of an array. */
#define SLIME_ELEMENT 0xFFFFu

/* Writes a message into a buffer. The first error is stored and makes the
 * following calls ineffective, so it is enough to check slime_finish(). */
typedef struct {
    uint8_t *buf;
    size_t cap;
    size_t len;
    size_t payload; /* start of the payload */
    slime_error error;
    uint8_t depth;
    struct {
        size_t head; /* position of the descriptor */
        uint16_t count;
        uint8_t elem;
        bool is_array;
    } stack[SLIME_MAX_DEPTH];
} slime_writer;

void slime_begin(slime_writer *w, uint8_t *buf, size_t cap,
                 slime_message_type type, bool crc,
                 const uint8_t *id, uint8_t id_len,
                 const uint8_t *schema, uint8_t schema_len);

/* Write a parameter with the given ID or, inside an array, an element with
 * SLIME_ELEMENT as ID. */
void slime_put_null(slime_writer *w, uint16_t id);
void slime_put_bool(slime_writer *w, uint16_t id, bool v);
void slime_put_int8(slime_writer *w, uint16_t id, int8_t v);
void slime_put_int16(slime_writer *w, uint16_t id, int16_t v);
void slime_put_int32(slime_writer *w, uint16_t id, int32_t v);
void slime_put_int64(slime_writer *w, uint16_t id, int64_t v);
void slime_put_float(slime_writer *w, uint16_t id, float v);
void slime_put_double(slime_writer *w, uint16_t id, double v);

/* Use the shortest type that can contain the value or, inside an array, the
 * type of the elements. The length is in bytes. */
void slime_put_text(slime_writer *w, uint16_t id, const char *s, size_t len);
void slime_put_binary(slime_writer *w, uint16_t id, const uint8_t *b, size_t len);

/* Writes a text or binary value with an explicit type. */
void slime_put_bytes(slime_writer *w, uint16_t id, slime_type type,
                     const void *data, size_t len);

/* Open an array or map, to be closed with slime_end(). */
void slime_begin_array(slime_writer *w, uint16_t id, slime_type elem);
void slime_begin_map(slime_writer *w, uint16_t id);
void slime_end(slime_writer *w);

/* Completes and validates the message, storing its size in len. */
slime_error slime_finish(slime_writer *w, size_t *len);

/* CRC-32/ISO-HDLC. */
uint32_t slime_crc32(const uint8_t *data, size_t len);

#ifdef __cplusplus
}
#endif

#endif
