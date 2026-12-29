package slime

import (
	"bytes"
	"encoding/hex"
	"encoding/json"
	"errors"
	"fmt"
	"os"
	"strconv"
	"strings"
	"testing"
)

type vectorParam struct {
	ID    uint16
	Type  string
	Value json.RawMessage
}

type vectors struct {
	Version int
	Valid   []struct {
		Name, Hex string
		Message   struct {
			Type, ID, Schema string
			CRC              bool
			Params           []vectorParam
		}
	}
	Invalid  []struct{ Name, Error, Hex string }
	Exchange []struct{ Name, Error, Hex string }
}

var typeNames = []string{
	"bool", "int8", "int16", "int32", "int64", "float", "double",
	"short_binary", "medium_binary", "long_binary", "short_text", "medium_text",
	"null", "long_text", "array", "map",
}

var messageNames = []string{
	"GENERIC", "GET", "POST", "PUT", "DELETE", "SUBSCRIBE", "UNSUBSCRIBE", "EVENT",
	"OK", "ACCEPTED", "INVALID_REQUEST", "UNAUTHORIZED", "FORBIDDEN", "NOT_FOUND",
	"TIMEOUT", "SERVER_ERROR",
}

var errorNames = map[string]error{
	"truncated": ErrTruncated, "trailing_data": ErrTrailing, "version": ErrVersion,
	"length": ErrLength, "crc": ErrCRC, "payload": ErrPayload, "bool": ErrBool,
	"utf8": ErrUTF8, "duplicate": ErrDuplicate, "limit": ErrLimit,
}

var exchangeErrorNames = map[string]error{
	"missing_id": ErrMissingID, "missing_schema": ErrMissingSchema,
	"unexpected_schema": ErrUnexpectedSchema, "unexpected_payload": ErrUnexpectedPayload,
	"error_payload": ErrErrorPayload,
}

func index(t testing.TB, names []string, name string) uint8 {
	t.Helper()
	for i, n := range names {
		if n == name {
			return uint8(i)
		}
	}
	t.Fatalf("unknown name %q", name)
	return 0
}

func unhex(t testing.TB, s string) []byte {
	t.Helper()
	b, err := hex.DecodeString(s)
	if err != nil {
		t.Fatal(err)
	}
	return b
}

func loadVectors(t testing.TB) vectors {
	t.Helper()
	data, err := os.ReadFile("../testdata/vectors.json")
	if err != nil {
		t.Fatal(err)
	}
	var v vectors
	if err := json.Unmarshal(data, &v); err != nil {
		t.Fatal(err)
	}
	if v.Version != Version || len(v.Valid) == 0 || len(v.Invalid) == 0 {
		t.Fatal("unexpected vectors")
	}
	return v
}

func TestExchangeVectors(t *testing.T) {
	v := loadVectors(t)
	if len(v.Exchange) == 0 {
		t.Fatal("exchange vectors are empty")
	}
	for _, c := range v.Exchange {
		t.Run(c.Name, func(t *testing.T) {
			var want error
			if c.Error != "" {
				var ok bool
				want, ok = exchangeErrorNames[c.Error]
				if !ok {
					t.Fatalf("unknown exchange error %q", c.Error)
				}
			}
			m, err := Decode(unhex(t, c.Hex))
			if err != nil {
				t.Fatalf("Decode: %v", err)
			}
			if err := m.Check(); !errors.Is(err, want) {
				t.Errorf("Check = %v; want %v", err, want)
			}
		})
	}
}

func TestCheckInvalidMessageType(t *testing.T) {
	if err := (&Message{Type: 16}).Check(); !errors.Is(err, ErrValue) {
		t.Errorf("Check = %v; want %v", err, ErrValue)
	}
}

func vectorParams(t testing.TB, params []vectorParam) []Param {
	var out []Param
	for _, p := range params {
		out = append(out, Param{p.ID, vectorValue(t, Type(index(t, typeNames, p.Type)), p.Value)})
	}
	return out
}

func vectorValue(t testing.TB, typ Type, raw json.RawMessage) Value {
	t.Helper()
	parse := func(v any) {
		if err := json.Unmarshal(raw, v); err != nil {
			t.Fatal(err)
		}
	}
	check := func(err error) {
		if err != nil {
			t.Fatal(err)
		}
	}
	var s string
	switch typ {
	case TypeNull:
		return Null()
	case TypeBool:
		var b bool
		parse(&b)
		return Bool(b)
	case TypeArray:
		var a struct {
			Elem   string
			Values []json.RawMessage
		}
		parse(&a)
		elem := Type(index(t, typeNames, a.Elem))
		var elems []Value
		for _, e := range a.Values {
			elems = append(elems, vectorValue(t, elem, e))
		}
		return Array(elem, elems...)
	case TypeMap:
		var params []vectorParam
		parse(&params)
		return Map(vectorParams(t, params)...)
	}
	parse(&s)
	switch typ {
	case TypeInt8, TypeInt16, TypeInt32, TypeInt64:
		n, err := strconv.ParseInt(s, 10, 8*typ.fixedSize())
		check(err)
		return map[Type]Value{
			TypeInt8: Int8(int8(n)), TypeInt16: Int16(int16(n)),
			TypeInt32: Int32(int32(n)), TypeInt64: Int64(n),
		}[typ]
	case TypeFloat:
		f, err := strconv.ParseFloat(s, 32)
		check(err)
		return Float(float32(f))
	case TypeDouble:
		f, err := strconv.ParseFloat(s, 64)
		check(err)
		return Double(f)
	}
	if typ.isText() {
		return Text(s).As(typ)
	}
	return Binary(unhex(t, s)).As(typ)
}

// dump returns the content of a message as text, in the format of
// c/test/slime_tool.c. It uses only the public accessors.
func dump(m *Message) string {
	var b strings.Builder
	crc := 0
	if m.CRC {
		crc = 1
	}
	fmt.Fprintf(&b, "type=%d,crc=%d,id=%x,schema=%x,", m.Type, crc, m.ID, m.Schema)
	dumpParams(&b, m.Params)
	return b.String()
}

func dumpParams(b *strings.Builder, params []Param) {
	for _, p := range params {
		fmt.Fprintf(b, "%d:", p.ID)
		dumpValue(b, p.Value)
	}
}

func dumpValue(b *strings.Builder, v Value) {
	b.WriteString(typeNames[v.Type()])
	if n, ok := v.Int(); ok {
		fmt.Fprintf(b, "=%d", n)
	} else if x, ok := v.Bool(); ok {
		fmt.Fprintf(b, "=%d", map[bool]int{true: 1}[x])
	} else if _, ok := v.Float(); ok {
		fmt.Fprintf(b, "=%x", v.bits)
	} else if s, ok := v.Text(); ok {
		fmt.Fprintf(b, "=%x", s)
	} else if d, ok := v.Binary(); ok {
		fmt.Fprintf(b, "=%x", d)
	} else if elem, elems, ok := v.Array(); ok {
		fmt.Fprintf(b, "<%s>*%d[", typeNames[elem], len(elems))
		for _, e := range elems {
			dumpValue(b, e)
		}
		b.WriteString("]")
	} else if params, ok := v.Map(); ok {
		fmt.Fprintf(b, "*%d[", len(params))
		dumpParams(b, params)
		b.WriteString("]")
	}
	b.WriteString(",")
}

func TestVectors(t *testing.T) {
	v := loadVectors(t)
	for _, c := range v.Valid {
		t.Run(c.Name, func(t *testing.T) {
			want := &Message{
				Type: MessageType(index(t, messageNames, c.Message.Type)), CRC: c.Message.CRC,
				ID: unhex(t, c.Message.ID), Schema: unhex(t, c.Message.Schema),
				Params: vectorParams(t, c.Message.Params),
			}
			encoded, err := want.Encode()
			if err != nil || hex.EncodeToString(encoded) != c.Hex {
				t.Errorf("Encode = %x, %v; want %s", encoded, err, c.Hex)
			}
			got, err := Decode(unhex(t, c.Hex))
			if err != nil {
				t.Fatal(err)
			}
			if dump(got) != dump(want) {
				t.Errorf("Decode = %s; want %s", dump(got), dump(want))
			}
		})
	}
	for _, c := range v.Invalid {
		t.Run(c.Name, func(t *testing.T) {
			want, ok := errorNames[c.Error]
			if !ok {
				t.Fatalf("unknown error %q", c.Error)
			}
			if _, err := Decode(unhex(t, c.Hex)); !errors.Is(err, want) {
				t.Errorf("error = %v; want %v", err, want)
			}
		})
	}
}

func TestEncodeErrors(t *testing.T) {
	nested := func(depth int) Value {
		v := Map()
		for i := 1; i < depth; i++ {
			v = Map(Param{1, v})
		}
		return v
	}
	for _, c := range []struct {
		name string
		m    Message
		want error
	}{
		{"max depth", Message{Params: []Param{{1, nested(MaxDepth)}}}, nil},
		{"over max depth", Message{Params: []Param{{1, nested(MaxDepth + 1)}}}, ErrLimit},
		{"long id", Message{ID: make([]byte, 9)}, ErrLength},
		{"message type", Message{Type: 16}, ErrValue},
		{"parameter id", Message{Params: []Param{{4096, Null()}}}, ErrValue},
		{"duplicate", Message{Params: []Param{{1, Null()}, {1, Null()}}}, ErrDuplicate},
		{"utf-8", Message{Params: []Param{{1, Text("\xff")}}}, ErrUTF8},
		{"mixed array", Message{Params: []Param{{1, Array(TypeInt8, Int16(1))}}}, ErrValue},
		{"too many elements", Message{Params: []Param{{1, Array(TypeNull, make([]Value, 0)...)}, {2, Array(TypeBool, make([]Value, 4096)...)}}}, ErrValue},
		{"text too long", Message{Params: []Param{{1, Text(strings.Repeat("a", 256)).As(TypeShortText)}}}, ErrValue},
	} {
		prefix := []byte("prefix")
		out, err := c.m.Append(prefix)
		if !errors.Is(err, c.want) {
			t.Errorf("%s: error = %v; want %v", c.name, err, c.want)
		}
		if err != nil && !bytes.Equal(out, prefix) {
			t.Errorf("%s: output changed", c.name)
		}
	}
}

func TestShortestType(t *testing.T) {
	for n, want := range map[int]Type{255: TypeShortText, 256: TypeMediumText, 65535: TypeMediumText, 65536: TypeLongText} {
		v := Text(strings.Repeat("a", n))
		if v.Type() != want {
			t.Errorf("%d bytes: type %d; want %d", n, v.Type(), want)
		}
		b, err := (&Message{Params: []Param{{1, v}, {2, TextArray("a", strings.Repeat("a", n))}}}).Encode()
		if err != nil {
			t.Fatal(err)
		}
		m, err := Decode(b)
		if err != nil {
			t.Fatal(err)
		}
		if elem, elems, _ := m.Params[1].Value.Array(); elem != want || len(elems) != 2 {
			t.Errorf("%d bytes: array of type %d", n, elem)
		}
	}
}

func FuzzDecode(f *testing.F) {
	v := loadVectors(f)
	for _, c := range v.Valid {
		f.Add(unhex(f, c.Hex))
	}
	for _, c := range v.Invalid {
		f.Add(unhex(f, c.Hex))
	}
	f.Fuzz(func(t *testing.T, data []byte) {
		m, err := Decode(data)
		if err != nil {
			return
		}
		// The format has a single encoding for a given content.
		b, err := m.Encode()
		if err != nil || !bytes.Equal(b, data) {
			t.Fatalf("Encode = %x, %v; want %x", b, err, data)
		}
	})
}
