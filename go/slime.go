// Package slime encodes and decodes SLiMe (Structured Lightweight Message
// Protocol) messages.
//
// It handles message encoding and decoding, and checks message exchange rules
// with Message.Check. Transport and subscriptions are left to the application.
package slime

import (
	"encoding/binary"
	"errors"
	"hash/crc32"
)

const (
	// Version is the supported protocol version.
	Version = 1
	// PrefixSize is the number of bytes needed by FrameSize.
	PrefixSize = 6
	// MaxDepth is the maximum nesting of arrays and maps. A container located
	// directly in the payload is at level 1.
	MaxDepth = 8

	maxFieldLen = 8
	maxParamID  = 4095
	maxElements = 4095
	maxEntries  = 65535
	crcFlag     = 0x10
	crcSize     = 4
)

// Errors returned, possibly wrapped, when encoding or decoding.
var (
	ErrTruncated         = errors.New("slime: message is truncated")
	ErrTrailing          = errors.New("slime: unexpected data after the message")
	ErrVersion           = errors.New("slime: unsupported version")
	ErrLength            = errors.New("slime: ID or schema longer than 8 bytes")
	ErrCRC               = errors.New("slime: CRC mismatch")
	ErrPayload           = errors.New("slime: parameter exceeds the payload")
	ErrBool              = errors.New("slime: invalid bool value")
	ErrUTF8              = errors.New("slime: text is not valid UTF-8")
	ErrDuplicate         = errors.New("slime: duplicate parameter ID")
	ErrLimit             = errors.New("slime: implementation limit exceeded")
	ErrValue             = errors.New("slime: value cannot be encoded")
	ErrMissingID         = errors.New("slime: message ID is missing")
	ErrMissingSchema     = errors.New("slime: message schema is missing")
	ErrUnexpectedSchema  = errors.New("slime: message schema is unexpected")
	ErrUnexpectedPayload = errors.New("slime: message payload is unexpected")
	ErrErrorPayload      = errors.New("slime: invalid error payload")
)

// MessageType is the 4-bit type of a message.
type MessageType uint8

// Message types.
const (
	Generic MessageType = iota
	Get
	Post
	Put
	Delete
	Subscribe
	Unsubscribe
	Event
	OK
	Accepted
	InvalidRequest
	Unauthorized
	Forbidden
	NotFound
	Timeout
	ServerError
)

// IsResponse reports whether t is a response type.
func (t MessageType) IsResponse() bool { return t&0x8 != 0 }

// Message is a SLiMe message.
type Message struct {
	Type   MessageType
	CRC    bool   // whether the message ends with a CRC
	ID     []byte // 0 to 8 bytes
	Schema []byte // 0 to 8 bytes
	Params []Param
}

// Check validates the message exchange rules for m. Encode and Decode do not
// call Check, so callers can choose when to validate exchange rules.
func (m *Message) Check() error {
	if m.Type > ServerError {
		return ErrValue
	}
	if m.Type != Generic && m.Type != Event && len(m.ID) == 0 {
		return ErrMissingID
	}
	if m.Type >= Get && m.Type <= Event && len(m.Schema) == 0 {
		return ErrMissingSchema
	}
	if m.Type >= InvalidRequest && len(m.Schema) != 0 {
		return ErrUnexpectedSchema
	}
	if m.Type == Accepted && len(m.Params) != 0 {
		return ErrUnexpectedPayload
	}
	if m.Type >= InvalidRequest {
		for _, p := range m.Params {
			switch p.ID {
			case 1:
				if p.Value.Type() != TypeInt16 {
					return ErrErrorPayload
				}
			case 2:
				if !p.Value.Type().isText() {
					return ErrErrorPayload
				}
			}
		}
	}
	return nil
}

// Param is a parameter of a payload or of a map.
type Param struct {
	ID    uint16 // 0 to 4095
	Value Value
}

// FrameSize returns the total size of the message that starts with prefix,
// which must contain at least PrefixSize bytes. On stream transports it tells
// how many bytes to read; check it against a limit before allocating memory.
func FrameSize(prefix []byte) (uint64, error) {
	if len(prefix) < PrefixSize {
		return 0, ErrTruncated
	}
	if prefix[0]>>5 != Version {
		return 0, ErrVersion
	}
	idLen, schemaLen := prefix[1]>>4, prefix[1]&0xF
	if idLen > maxFieldLen || schemaLen > maxFieldLen {
		return 0, ErrLength
	}
	size := PrefixSize + uint64(idLen) + uint64(schemaLen) + uint64(binary.BigEndian.Uint32(prefix[2:]))
	if prefix[0]&crcFlag != 0 {
		size += crcSize
	}
	return size, nil
}

// Decode decodes exactly one message. The result refers to the memory of data,
// which must not be modified while the message is in use.
func Decode(data []byte) (*Message, error) {
	size, err := FrameSize(data)
	if err != nil {
		return nil, err
	}
	if uint64(len(data)) < size {
		return nil, ErrTruncated
	}
	if uint64(len(data)) > size {
		return nil, ErrTrailing
	}
	m := &Message{Type: MessageType(data[0] & 0xF), CRC: data[0]&crcFlag != 0}
	if m.CRC {
		body := data[:len(data)-crcSize]
		if crc32.ChecksumIEEE(body) != binary.BigEndian.Uint32(data[len(body):]) {
			return nil, ErrCRC
		}
		data = body
	}
	idEnd := PrefixSize + int(data[1]>>4)
	schemaEnd := idEnd + int(data[1]&0xF)
	m.ID = data[PrefixSize:idEnd:idEnd]
	m.Schema = data[idEnd:schemaEnd:schemaEnd]

	d := decoder{data: data[schemaEnd:]}
	m.Params, err = d.params(-1, 0)
	if err != nil {
		return nil, err
	}
	return m, nil
}

// Encode returns the encoded message.
func (m *Message) Encode() ([]byte, error) { return m.Append(nil) }

// Append appends the encoded message to dst. On error it returns dst unchanged.
func (m *Message) Append(dst []byte) ([]byte, error) {
	if m.Type > ServerError {
		return dst, ErrValue
	}
	if len(m.ID) > maxFieldLen || len(m.Schema) > maxFieldLen {
		return dst, ErrLength
	}
	start := len(dst)
	first := byte(Version<<5) | byte(m.Type)
	if m.CRC {
		first |= crcFlag
	}
	b := append(dst, first, byte(len(m.ID)<<4|len(m.Schema)), 0, 0, 0, 0)
	b = append(b, m.ID...)
	b = append(b, m.Schema...)
	payload := len(b)
	b, err := appendParams(b, m.Params, 0)
	if err != nil {
		return dst, err
	}
	n := uint64(len(b) - payload)
	if n > 0xFFFFFFFF {
		return dst, ErrLimit
	}
	binary.BigEndian.PutUint32(b[start+2:], uint32(n))
	if m.CRC {
		b = binary.BigEndian.AppendUint32(b, crc32.ChecksumIEEE(b[start:]))
	}
	return b, nil
}
