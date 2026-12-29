# SLiMe for C

C99 library consisting of `slime.h` and `slime.c`, without dependencies or dynamic allocation. Decoded values refer directly to the received buffer.

```c
uint8_t buf[64];
const uint8_t schema[] = {0x00, 0x01};
size_t len;
slime_writer w;

slime_begin(&w, buf, sizeof buf, SLIME_MSG_EVENT, true, NULL, 0, schema, sizeof schema);
slime_put_int16(&w, 1, 42);
slime_put_text(&w, 2, "roof", 4);
if (slime_finish(&w, &len) != SLIME_OK) { /* error */ }

slime_message msg;
slime_value value;
if (slime_decode(buf, len, &msg) == SLIME_OK && slime_find(&msg, 1, &value)) {
    int64_t n = slime_int(&value);
}
```

Texts are not terminated by a zero byte: use `value.data` together with `value.len`.

`slime_decode()` verifies only the format. To also verify the exchange rules, such as a missing message ID or schema, call `slime_check()` on the decoded message.

## Limits

Both can be changed when compiling:

- `SLIME_MAX_DEPTH`: nesting levels, 8 by default (the protocol requires at least 4)
- `SLIME_MAX_PAYLOAD`: payload size in bytes, 65535 by default (the protocol requires at least 1024)

Duplicate parameters are detected without using additional memory, by comparing each one with the previous ones: with many parameters the time grows quadratically, so keep the payload limit as low as possible.

`double` must be 64 bits: the library does not compile on platforms where it is 32 bits, such as some AVR toolchains.

## Tests

```bash
make test
```

The [shared vectors](../testdata/vectors.json) are verified by the [Go tests](../go), which compile this library.
