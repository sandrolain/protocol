# Structured LIghtweight MEssage Protocol (SLiMe)

The purpose of the SLiMe (Structured Lightweight Message Protocol) is to provide a lightweight communication method for channels based on TCP or UDP.  
It is designed primarily for microcontrollers and IoT devices, for exchanging telemetry and commands.

The protocol primarily consists of three parts:

- a header and optional sequences that contain information about message interpretation
- a format for serializing the payload that allows for semi-structured data definition
- an optional CRC for detecting accidental corruption of the message

## Message Format

### Byte and Bit Order

All multi-byte numeric fields are encoded in **big-endian** (network byte order). This applies to the payload length, parameter keys, array descriptors, value lengths, map entry counts, integer and floating-point values, and the CRC.  
Signed integers use two's complement; `float` and `double` use IEEE 754 binary32 and binary64.  
When the message ID or the message schema is interpreted as a number, it is a big-endian unsigned integer.

Bits are numbered starting from the most significant: bit 0 is the most significant bit of the first byte.

### Message Layout

<table>
  <thead>
    <tr>
      <th>octet</th>
      <th colspan="8">0</th>
      <th colspan="8">1</th>
    </tr>
    <tr>
      <th>bit</th>
      <th>0</th>
      <th>1</th>
      <th>2</th>
      <th>3</th>
      <th>4</th>
      <th>5</th>
      <th>6</th>
      <th>7</th>
      <th>8</th>
      <th>9</th>
      <th>10</th>
      <th>11</th>
      <th>12</th>
      <th>13</th>
      <th>14</th>
      <th>15</th>
    </tr>
  </thead>
  <tbody>
    <tr>
      <th>header</th>
      <td colspan="3">version</td>
      <td>CRC flag</td>
      <td colspan="4">message type</td>
      <td colspan="4">ID length</td>
      <td colspan="4">Schema length</td>
    </tr>
    <tr>
      <th rowspan="2">Payload length</th>
      <td colspan="16">0-2 bytes</td>
    </tr>
    <tr>
      <td colspan="16">2-4 bytes</td>
    </tr>
    <tr>
      <th rowspan="4">Message ID</th>
      <td colspan="16">0-2 bytes</td>
    </tr>
    <tr>
      <td colspan="16">2-4 bytes</td>
    </tr>
    <tr>
      <td colspan="16">4-6 bytes</td>
    </tr>
    <tr>
      <td colspan="16">6-8 bytes</td>
    </tr>
    <tr>
      <th rowspan="4">Message Schema</th>
      <td colspan="16">0-2 bytes</td>
    </tr>
    <tr>
      <td colspan="16">2-4 bytes</td>
    </tr>
    <tr>
      <td colspan="16">4-6 bytes</td>
    </tr>
    <tr>
      <td colspan="16">6-8 bytes</td>
    </tr>
    <tr>
      <th>Payload</th>
      <td colspan="16">
        0-N bytes
      </td>
    </tr>
    <tr>
      <th rowspan="2">CRC</th>
      <td colspan="16">
        0-2 bytes
      </td>
    </tr>
    <tr>
      <td colspan="16">
        2-4 bytes
      </td>
    </tr>
  </tbody>
</table>

### Header

#### Version

The bits 0-2 of the header (the first 3 bits of the first byte) indicate the version of the protocol.  
The possible values range from 0 to 7. The version described in this document is `1`.

A message with an unsupported version is invalid. Since its layout is unknown, the receiver must discard it without responding and, on stream transports, close the connection.

#### CRC Flag

The 3rd bit of the header indicates if there is a CRC at the end of the message:

- `0`: no CRC
- `1`: with CRC

#### Message Type

The message type is identified by a sequence of 4 bits.

The first bit indicates whether the message is a request or a response:

- `0`: request
- `1`: response

The next 3 bits indicate the type of request or response.

The values for request messages are:

- `0b0000`: GENERIC / UNDEFINED
- `0b0001`: GET
- `0b0010`: POST
- `0b0011`: PUT
- `0b0100`: DELETE
- `0b0101`: SUBSCRIBE
- `0b0110`: UNSUBSCRIBE
- `0b0111`: EVENT (no response)

The values for response messages are:

- `0b1000`: OK (With payload)
- `0b1001`: ACCEPTED (No payload present)
- `0b1010`: INVALID REQUEST
- `0b1011`: UNAUTHORIZED
- `0b1100`: FORBIDDEN
- `0b1101`: NOT FOUND
- `0b1110`: TIMEOUT
- `0b1111`: SERVER ERROR

The meaning of each type and the related rules are described in [Message Exchange](#message-exchange).

#### ID Length

The bits 8-11 of the header (the first 4 bits of the second byte) indicate the length in bytes of the message ID.  
The possible values range from 0 to 8. Values from 9 to 15 make the message invalid.

#### Schema Length

The bits 12-15 of the header (the last 4 bits of the second byte) indicate the length in bytes of the message schema.
The possible values range from 0 to 8. Values from 9 to 15 make the message invalid.

### Payload Length

The payload length is an unsigned 32-bit integer (4 bytes) that immediately follows the header and is always present.  
It indicates the length in bytes of the payload only, excluding the header, the payload length field itself, the message ID, the message schema and the CRC. A message without payload has a payload length of `0`.

The total size in bytes of a message is therefore:

```text
2 (header) + 4 (payload length) + ID length + schema length + payload length + (4 if the CRC flag is set, otherwise 0)
```

On stream transports such as TCP, the receiver reads the first 6 bytes, calculates the total size and then reads the remaining bytes; the next message starts immediately after.  
On datagram transports such as UDP, each datagram contains exactly one message, and a datagram whose size differs from the calculated total size must be discarded.

Values from 9 to 15 in the ID length or schema length prevent the total size from being calculated: the receiver must discard the message without responding and, on stream transports, close the connection.

### Message ID

The message ID is a sequence of bytes that serves to identify the uniqueness of the message and possibly to identify a response message to the related request message. The sequence of bytes can be interpreted as a numerical value or as a string.  
The length of the ID is variable between 0 and 8 bytes and depends on what is indicated in the appropriate section of the header.

The message ID is mandatory in every request that expects a response, and the response must repeat it identically, with the same length. It must be unique among the sender's requests still awaiting a response.  
It is optional in EVENT messages, where it can be used to detect duplicates.

### Message Schema

The message schema is a sequence of bytes that serves to identify the type of data structure and the meaning of the payload values. The sequence of bytes can be interpreted as a numerical value or as a string.  
The length of the schema is variable between 0 and 8 bytes and depends on what is indicated in the appropriate section of the header.

SLiMe does not predefine any schema: each application defines its own schemas and the identifier assigned to each one. Identifiers are only meaningful within the application, so the communicating parties must share the same definitions.  
Two identifiers are equal only if they have the same length and the same bytes: `01` and `00 01` identify different schemas.

The message schema is mandatory in all requests except GENERIC. The rules for responses are described in [Message Exchange](#message-exchange).

### Payload

The payload is composed of a sequence of parameters divided into key-value pairs.

The key has a size of 2 bytes, while the value has a variable size.

The first 4 bits of the key indicate the type of the value:

- `0b0000`: bool (1 byte, valori ammessi 0x00 e 0x01)
- `0b0001`: int8 (1 byte)
- `0b0010`: int16 (2 byte)
- `0b0011`: int32 (4 byte)
- `0b0100`: int64 (8 byte)
- `0b0101`: float (4 byte)
- `0b0110`: double (8 byte)
- `0b0111`: short binary (length specified by 1 byte)
- `0b1000`: medium binary (length specified by 2 byte)
- `0b1001`: long binary (length specified by 4 byte)
- `0b1010`: short text (length specified by 1 byte)
- `0b1011`: medium text (length specified by 2 byte)
- `0b1100`: null (0 byte)
- `0b1101`: long text (length specified by 4 byte)
- `0b1110`: array (type and length specified by 2 byte with same logic of Param ID)
- `0b1111`: map (number of entries specified by 2 byte)

The following 12 bits of the key indicate the parameter ID, which can be an integer from 0 to 4095.

The parameters follow one another without padding until the number of bytes indicated by the payload length is reached. A parameter that extends beyond the end of the payload makes the message invalid.

The receiver must ignore parameters with an unknown ID, using the type to determine how many bytes to skip.  
The same parameter ID must not appear more than once in the same payload or in the same map: duplicates make the message invalid. The same ID can be used in different maps.

The value of the parameter is specified based on the type indicated in the key.

#### bool

The `bool` type admits two values:

- `0x00`: false
- `0x01`: true

Any other value makes the message invalid.

#### int8

The `int8` type requires 1 byte and allows for a signed integer value ranging from -128 to 127.

#### int16

The `int16` type requires 2 bytes and allows for a signed integer value ranging from -32_768 to 32_767.

#### int32

The `int32` type requires 4 bytes and allows for a signed integer value ranging from -2_147_483_648 to 2_147_483_647.

#### int64

The `int64` type requires 8 bytes and allows for a signed integer value ranging from -9_223_372_036_854_775_808 to 9_223_372_036_854_775_807.

#### float

The `float` type requires 4 bytes and allows for a signed floating-point value.

#### double

The `double` type requires 8 bytes and allows for a signed floating-point value.

#### short binary

The `short binary` type is formed by a variable number of bytes.
The first byte indicates the length in bytes of the value (from 0 to 255), followed by the byte sequence.

#### medium binary

The `medium binary` type is formed by a variable number of bytes.
The first 2 bytes indicate the length in bytes of the value (from 0 to 65_535), followed by the byte sequence.

#### long binary

The `long binary` type is formed by a variable number of bytes.
The first 4 bytes indicate the length in bytes of the value (from 0 to 4_294_967_295), followed by the byte sequence.

#### short text

The `short text` type is formed by a variable number of bytes.
The first byte indicates the length in bytes of the value (from 0 to 255), followed by the byte sequence.
Structurally equivalent to `short binary`, the value should be interpreted as a UTF-8 string.

#### medium text

The `medium text` type is formed by a variable number of bytes.
The first 2 bytes indicate the length in bytes of the value (from 0 to 65_535), followed by the byte sequence.  
Structurally equivalent to `medium binary`, the value should be interpreted as a UTF-8 string.

#### long text

The `long text` type is formed by a variable number of bytes.
The first 4 bytes indicate the length in bytes of the value (from 0 to 4_294_967_295), followed by the byte sequence.
Structurally equivalent to `long binary`, the value should be interpreted as a UTF-8 string.

For all the `text` types, a value that is not valid UTF-8 makes the message invalid.

#### null

The `null` type has no value bytes: the parameter consists of the key only.  
It indicates that the parameter is present but has no value, for example because of a faulty sensor, and is distinct from an omitted parameter.

#### array

The type `array` is formed by a variable number of bytes.
The first 2 bytes indicate the type of the elements and the length of the array.
The format of the first 2 bytes is similar to that of the key of the payload parameters:

- The first 4 bits indicate the type of the elements in the array
- The following 12 bits indicate the number of elements in the array (from 0 to 4095), not their size in bytes

The elements follow one another without padding. Each element is encoded exactly like a parameter value of the same type, but without the 2-byte key:

- `bool`, integer and floating-point elements occupy the fixed size of their type
- `null` elements occupy no bytes
- binary and text elements each start with their own length (1, 2 or 4 bytes, depending on the type)
- `array` elements each start with their own 2-byte type and length descriptor
- `map` elements each start with their own 2-byte number of entries

For example, the value of an array containing the two `short text` elements `"a"` and `"bc"` is:

```text
A0 02      short text elements, 2 elements
01 61      "a"
02 62 63   "bc"
```

#### map

The type `map` is formed by a variable number of bytes.  
The first 2 bytes indicate the number of entries in the map (from 0 to 65_535), not its size in bytes.  
The subsequent bytes are a sequence of exactly that number of parameters, each consisting of a 2-byte key and a value, which represent the key-value pairs of the map.  
The parameter sequence of the map is structurally equivalent to the main payload; it may therefore contain sub-structures of type `array` and `map`.

For example, the value of a map with a single `int8` entry with parameter ID `1` and value `5` is:

```text
00 01      1 entry
10 01 05   int8, parameter ID 1, value 5
```

### Implementation Limits

The format allows payloads of up to 4_294_967_295 bytes and does not limit nesting, but each implementation can set lower limits and must document them.  
Every implementation must accept at least:

- a payload of 1024 bytes
- 4 levels of nesting, where an `array` or `map` located directly in the payload is at level 1

A message that exceeds the limits of the receiver is treated as invalid. The receiver should check the payload length before allocating memory.

### CRC

The CRC is a sequence of 4 bytes (CRC-32) placed at the end of the message.
The presence of the CRC is optional and is indicated in the corresponding bit of the header.

The algorithm is CRC-32/ISO-HDLC, the same used by Ethernet, gzip and PNG:

- polynomial: `0x04C11DB7`
- initial value: `0xFFFFFFFF`
- input and output reflected: yes
- final XOR: `0xFFFFFFFF`
- check value for the ASCII string `123456789`: `0xCBF43926`

The CRC is calculated over all the bytes of the message that precede it, from the first byte of the header to the last byte of the payload, and is transmitted in big-endian.  
If the CRC does not match, the receiver must discard the message.

The CRC only detects accidental corruption: it is not a signature and does not protect against intentional tampering. Where authenticity or integrity against an attacker is required, a secure transport such as TLS or DTLS must be used.

## Message Exchange

### Requests

The operation is identified by the combination of the message type and the message schema: the schema identifies the resource, the type indicates the action to perform on it.

| Type | Message ID | Schema | Response |
| --- | --- | --- | --- |
| GENERIC | mandatory if a response is expected | optional | agreed between the parties |
| GET, POST, PUT, DELETE | mandatory | mandatory | yes |
| SUBSCRIBE, UNSUBSCRIBE | mandatory | mandatory | yes |
| EVENT | optional | mandatory | no |

GENERIC is intended for uses agreed between the parties and is the only request that can omit the schema.

### Responses

A response always repeats the message ID of the request.

- OK and ACCEPTED responses repeat the schema of the request, or omit it if the request had none. The schema therefore describes the resource in both directions.
- Error responses (from `0b1010` to `0b1111`) omit the schema and can contain the standard error payload.

The parameters of the standard error payload are all optional:

| Parameter ID | Type | Meaning |
| --- | --- | --- |
| 1 | `int16` | error code, defined by the application |
| 2 | `short text`, `medium text` or `long text` | human-readable description |

### Subscriptions and Events

A SUBSCRIBE request asks to receive the events of the schema indicated in the message. Its confirmation is an ACCEPTED response.  
Each EVENT carries the same schema as the subscription, which the client uses to recognize it. There can be only one subscription per schema for each client: repeating SUBSCRIBE renews the existing one.

An UNSUBSCRIBE request with the same schema ends the subscription, and is also confirmed with ACCEPTED, even if no subscription was active.

- On TCP, subscriptions end when the connection is closed.
- On UDP, subscriptions must expire. The client renews them by repeating SUBSCRIBE before the expiration; the duration is defined by the application.

EVENT messages can also be sent without a subscription, for example by a device that sends telemetry to a server.

### Invalid Messages

Unless otherwise specified, the receiver of an invalid request responds with INVALID REQUEST, repeating its message ID.  
The receiver must instead discard the message without responding when:

- the message is an EVENT or a response
- the message has no message ID
- the version is not supported, or the ID length or schema length is not valid
- the CRC does not match, or the datagram size is not the expected one

### Delivery

SLiMe does not provide delivery guarantees. On UDP, messages can be lost, duplicated or received out of order: timeouts, retransmissions, duplicate detection and ordering are the responsibility of the application.

## Implementations

- [go](go): Go library
- [c](c): C99 library without dynamic allocation, for microcontrollers

Both encode and decode messages, including the CRC, and provide an optional check of the rules on message ID, schema and payload described in [Message Exchange](#message-exchange). Transport, subscriptions and matching responses to requests are the responsibility of the application.

The file [testdata/vectors.json](testdata/vectors.json) contains valid and invalid messages, and cases for the exchange rules, that can be used to verify any implementation.

## Message Schema Description

The schema description defines the parameters associated with a message schema identifier, and is useful for validating and identifying them.

The JSON format described here is recommended but not mandatory: the parties can share the definitions in any other form. It is intended for documentation, validation and code generation; devices do not need to read it at runtime, and it is never transmitted as part of a message.

A published schema must not change in an incompatible way. Adding optional parameters preserves the schema ID, because receivers ignore unknown parameters. Any incompatible change, such as changing the type of a parameter or adding or removing a required parameter, requires a new schema ID.

A `null` value is compatible with any type declared in the schema, and satisfies the `required` constraint because the parameter is present.

### Schema Definition

A definition is a JSON object with two properties:

| Property | Required | Description |
| --- | --- | --- |
| `$schema` | no | path or URL of the JSON Schema that validates the definition |
| `$slime` | yes | content of the definition |

The JSON Schema is available in [slime.schema.json](slime.schema.json). Referencing it in `$schema` allows editors to validate the definition while it is being written; the path is relative to the definition file. The JSON Schema does not verify that parameter IDs and names are unique within a list: this check is the responsibility of the tools that process the definition.

Properties other than those described here are not allowed.

The `$slime` object contains:

| Property | Required | Description |
| --- | --- | --- |
| `id` | no | schema identifier; if specified, it must match the message schema |
| `name` | no | descriptive name of the schema |
| `parameters` | yes | list of the payload parameters |

The `id` is a string formed by `0x` followed by two hexadecimal digits for each byte, from 1 to 8 bytes. The digits indicate the exact bytes in transmission order, so `"0x01"` and `"0x0001"` are different identifiers.

### Parameter Definition

Each element of `parameters` contains:

| Property | Required | Description |
| --- | --- | --- |
| `id` | yes | parameter ID, from 0 to 4095, unique within the same list |
| `name` | yes | parameter name, unique within the same list |
| `type` | no | type of the value; if omitted, any type is accepted |
| `required` | no | if `true`, the parameter must be present; the default is `false` |
| `items` | only for `array` | definition of the array elements |
| `parameters` | only for `map` | list of the map parameters, with this same structure |

The `items` object contains `type`, which is required, and `items` or `parameters` when the elements are in turn of type `array` or `map`.

### Schema Types

| Schema type | Payload type |
| --- | --- |
| `bool`, `int8`, `int16`, `int32`, `int64`, `float`, `double` | type with the same name |
| `binary` | `short binary`, `medium binary` or `long binary` |
| `text` | `short text`, `medium text` or `long text` |
| `array` | `array` |
| `map` | `map` |

For `binary` and `text`, the sender should use the shortest variant that can contain the value, and the receiver must accept all of them. In an array, a single variant applies to all the elements, so it must be able to contain the longest one.

### Example

```json
{
  "$schema": "./slime.schema.json",
  "$slime": {
    "id": "0x0001",
    "name": "SensorReading",
    "parameters": [
      { "id": 1, "name": "sensorId", "type": "int16", "required": true },
      { "id": 2, "name": "label", "type": "text" },
      {
        "id": 3,
        "name": "samples",
        "type": "array",
        "items": { "type": "float" }
      },
      {
        "id": 4,
        "name": "position",
        "type": "map",
        "parameters": [
          { "id": 1, "name": "lat", "type": "double", "required": true },
          { "id": 2, "name": "lon", "type": "double", "required": true }
        ]
      }
    ]
  }
}
```

----

- 2 byte: protocl header
  - 3 bit version
  - 1 bit crc (0=nocrc, 1=crc32)
  - 4 bit type
    - 0b0xxx: Request
      - 0b0000: GENERIC / UNDEFINED
      - 0b0001: GET
      - 0b0010: POST
      - 0b0011: PUT
      - 0b0100: DELETE
      - 0b0101: SUBSCRIBE
      - 0b0110: UNSUBSCRIBE
      - 0b0111: EVENT (no response)
    - 0b1000: Response
      - 0b1000: OK (previsto payload)
      - 0b1001: ACCEPTED (non deve essere presente payload)
      - 0b1010: INVALID REQUEST
      - 0b1011: UNAUTHORIZED
      - 0b1100: FORBIDDEN
      - 0b1101: NOT FOUND
      - 0b1110: TIMEOUT
      - 0b1111: SERVER ERROR
  - 4 bit ID length (valori validi nel range da 0-8)
  - 4 bit schema length (valori validi nel range da 0-8)
- 4 byte payload length (payload only, big-endian)
- (0-8) byte ID
- (0-8) byte schema
- N byte payload
  - 2 byte Param ID
    - 4 bit type
      - 0b0000: bool (1 byte, valori ammessi 0x00 e 0x01)
      - 0b0001: int8 (1 byte)
      - 0b0010: int16 (2 byte)
      - 0b0011: int32 (4 byte)
      - 0b0100: int64 (8 byte)
      - 0b0101: float (4 byte)
      - 0b0110: double (8 byte)
      - 0b0111: short binary (length specified by 1 byte)
      - 0b1000: medium binary (length specified by 2 byte)
      - 0b1001: long binary (length specified by 4 byte)
      - 0b1010: short text (length specified by 1 byte)
      - 0b1011: medium text (length specified by 2 byte)
      - 0b1100: null (0 byte)
      - 0b1101: long text (length specified by 4 byte)
      - 0b1110: array (type and length specified by 2 byte with same logic of Param ID)
      - 0b1111: map (number of entries specified by 2 byte)
    - 12 bit ID: values from 0 to 4095
- (0 or 4) byte CRC-32/ISO-HDLC, calculated over all the preceding bytes
