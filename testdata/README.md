# Test vectors

`vectors.json` contains messages for verifying SLiMe implementations.

- `valid`: `hex` is the complete message and `message` its content. Encoding `message` must produce exactly `hex`, and decoding `hex` must produce `message`.
- `invalid`: messages that must be rejected, with the reason in `error`.
- `exchange`: well-formed messages for verifying the exchange rules; `error` is empty if the message complies with them.

Values are represented as follows:

- integers and floating-point numbers are strings, to avoid losing precision; infinities are `+Inf` and `-Inf`
- binary values, message IDs and schemas are hexadecimal strings
- arrays are objects with the element type (`elem`) and the `values`
- maps are lists of parameters

The error names are not part of the protocol:

| Error | Meaning |
| --- | --- |
| `truncated` | the message is shorter than its calculated size |
| `trailing_data` | the message is longer than its calculated size |
| `version` | unsupported version |
| `length` | ID length or schema length greater than 8 |
| `crc` | the CRC does not match |
| `payload` | a parameter extends beyond the end of the payload |
| `bool` | `bool` value other than 0 and 1 |
| `utf8` | text that is not valid UTF-8 |
| `duplicate` | parameter ID repeated in the same payload or map |

Errors of the `exchange` section, in the order in which they are checked:

| Error | Meaning |
| --- | --- |
| `missing_id` | message ID missing in a request that requires it or in a response |
| `missing_schema` | schema missing in a request other than GENERIC |
| `unexpected_schema` | schema present in an error response |
| `unexpected_payload` | payload present in an ACCEPTED response |
| `error_payload` | parameter 1 or 2 of an error response with the wrong type |
