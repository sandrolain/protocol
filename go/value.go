package slime

import (
	"encoding/binary"
	"math"
	"unicode/utf8"
)

// Type is the 4-bit type of a value.
type Type uint8

// Value types.
const (
	TypeBool Type = iota
	TypeInt8
	TypeInt16
	TypeInt32
	TypeInt64
	TypeFloat
	TypeDouble
	TypeShortBinary
	TypeMediumBinary
	TypeLongBinary
	TypeShortText
	TypeMediumText
	TypeNull
	TypeLongText
	TypeArray
	TypeMap
)

// fixedSize returns the size of the types without a length, or -1.
func (t Type) fixedSize() int {
	switch t {
	case TypeNull:
		return 0
	case TypeBool, TypeInt8:
		return 1
	case TypeInt16:
		return 2
	case TypeInt32, TypeFloat:
		return 4
	case TypeInt64, TypeDouble:
		return 8
	}
	return -1
}

// lengthSize returns the size of the length of binary and text types, or 0.
func (t Type) lengthSize() int {
	switch t {
	case TypeShortBinary, TypeShortText:
		return 1
	case TypeMediumBinary, TypeMediumText:
		return 2
	case TypeLongBinary, TypeLongText:
		return 4
	}
	return 0
}

func (t Type) isText() bool {
	return t == TypeShortText || t == TypeMediumText || t == TypeLongText
}

// Value is a typed value. Create it with the functions of this package; the
// zero Value is the bool false.
type Value struct {
	typ    Type
	elem   Type
	bits   uint64 // scalar bits, or number of elements of an array of nulls
	data   []byte
	elems  []Value
	params []Param
}

// Null returns a null value.
func Null() Value { return Value{typ: TypeNull} }

// Bool returns a bool value.
func Bool(v bool) Value {
	if v {
		return Value{typ: TypeBool, bits: 1}
	}
	return Value{typ: TypeBool}
}

// Int8 returns an int8 value.
func Int8(v int8) Value { return Value{typ: TypeInt8, bits: uint64(uint8(v))} }

// Int16 returns an int16 value.
func Int16(v int16) Value { return Value{typ: TypeInt16, bits: uint64(uint16(v))} }

// Int32 returns an int32 value.
func Int32(v int32) Value { return Value{typ: TypeInt32, bits: uint64(uint32(v))} }

// Int64 returns an int64 value.
func Int64(v int64) Value { return Value{typ: TypeInt64, bits: uint64(v)} }

// Float returns a float value.
func Float(v float32) Value { return Value{typ: TypeFloat, bits: uint64(math.Float32bits(v))} }

// Double returns a double value.
func Double(v float64) Value { return Value{typ: TypeDouble, bits: math.Float64bits(v)} }

// Text returns a text value of the shortest type that can contain s.
func Text(s string) Value {
	return Value{typ: shortest(len(s), TypeShortText, TypeMediumText, TypeLongText), data: []byte(s)}
}

// Binary returns a binary value of the shortest type that can contain b. The
// value refers to the memory of b.
func Binary(b []byte) Value {
	return Value{typ: shortest(len(b), TypeShortBinary, TypeMediumBinary, TypeLongBinary), data: b}
}

func shortest(n int, short, medium, long Type) Type {
	switch {
	case n <= 0xFF:
		return short
	case n <= 0xFFFF:
		return medium
	}
	return long
}

// As returns a text or binary value converted to another length variant, for
// example TypeLongText. Other conversions make the value impossible to encode.
func (v Value) As(t Type) Value {
	if v.typ.lengthSize() == 0 || t.lengthSize() == 0 || v.typ.isText() != t.isText() {
		return Value{typ: 0xFF}
	}
	v.typ = t
	return v
}

// Array returns an array. All the elements must be of type elem, with one
// exception: text and binary elements are converted to the variant elem.
func Array(elem Type, elems ...Value) Value {
	v := Value{typ: TypeArray, elem: elem}
	if elem == TypeNull {
		for _, e := range elems {
			if e.typ != TypeNull {
				return Value{typ: 0xFF}
			}
		}
		v.bits = uint64(len(elems))
		return v
	}
	v.elems = make([]Value, len(elems))
	for i, e := range elems {
		if e.typ != elem && elem.lengthSize() != 0 {
			e = e.As(elem)
		}
		v.elems[i] = e
	}
	return v
}

// TextArray returns an array of texts, using the shortest type that can contain
// all of them.
func TextArray(items ...string) Value {
	longest := 0
	elems := make([]Value, len(items))
	for i, s := range items {
		longest = max(longest, len(s))
		elems[i] = Text(s)
	}
	return Array(shortest(longest, TypeShortText, TypeMediumText, TypeLongText), elems...)
}

// BinaryArray returns an array of binary values, using the shortest type that
// can contain all of them.
func BinaryArray(items ...[]byte) Value {
	longest := 0
	elems := make([]Value, len(items))
	for i, b := range items {
		longest = max(longest, len(b))
		elems[i] = Binary(b)
	}
	return Array(shortest(longest, TypeShortBinary, TypeMediumBinary, TypeLongBinary), elems...)
}

// Map returns a map with the given entries.
func Map(params ...Param) Value { return Value{typ: TypeMap, params: params} }

// Type returns the type of the value.
func (v Value) Type() Type { return v.typ }

// IsNull reports whether the value is null.
func (v Value) IsNull() bool { return v.typ == TypeNull }

// Bool returns the value of a bool.
func (v Value) Bool() (value, ok bool) { return v.bits == 1, v.typ == TypeBool }

// Int returns the value of any integer type.
func (v Value) Int() (value int64, ok bool) {
	switch v.typ {
	case TypeInt8:
		return int64(int8(v.bits)), true
	case TypeInt16:
		return int64(int16(v.bits)), true
	case TypeInt32:
		return int64(int32(v.bits)), true
	case TypeInt64:
		return int64(v.bits), true
	}
	return 0, false
}

// Float returns the value of a float or double.
func (v Value) Float() (value float64, ok bool) {
	switch v.typ {
	case TypeFloat:
		return float64(math.Float32frombits(uint32(v.bits))), true
	case TypeDouble:
		return math.Float64frombits(v.bits), true
	}
	return 0, false
}

// Text returns the value of any text type.
func (v Value) Text() (value string, ok bool) {
	if !v.typ.isText() {
		return "", false
	}
	return string(v.data), true
}

// Binary returns the value of any binary type.
func (v Value) Binary() (value []byte, ok bool) {
	if v.typ.lengthSize() == 0 || v.typ.isText() {
		return nil, false
	}
	return v.data, true
}

// Array returns the type of the elements and the elements of an array.
func (v Value) Array() (elem Type, elems []Value, ok bool) {
	if v.typ != TypeArray {
		return 0, nil, false
	}
	if v.elem == TypeNull {
		elems = make([]Value, v.bits)
		for i := range elems {
			elems[i] = Null()
		}
		return v.elem, elems, true
	}
	return v.elem, v.elems, true
}

// Map returns the entries of a map.
func (v Value) Map() (params []Param, ok bool) { return v.params, v.typ == TypeMap }

// idSet detects duplicate parameter IDs.
type idSet [(maxParamID + 1) / 64]uint64

func (s *idSet) add(id uint16) bool {
	bit := uint64(1) << (id % 64)
	seen := s[id/64]&bit != 0
	s[id/64] |= bit
	return !seen
}

func appendParams(b []byte, params []Param, depth int) ([]byte, error) {
	var seen idSet
	var err error
	for _, p := range params {
		if p.ID > maxParamID || p.Value.typ > TypeMap {
			return nil, ErrValue
		}
		if !seen.add(p.ID) {
			return nil, ErrDuplicate
		}
		b = binary.BigEndian.AppendUint16(b, uint16(p.Value.typ)<<12|p.ID)
		if b, err = p.Value.append(b, depth); err != nil {
			return nil, err
		}
	}
	return b, nil
}

func (v Value) append(b []byte, depth int) ([]byte, error) {
	switch v.typ.fixedSize() {
	case 0:
		return b, nil
	case 1:
		return append(b, byte(v.bits)), nil
	case 2:
		return binary.BigEndian.AppendUint16(b, uint16(v.bits)), nil
	case 4:
		return binary.BigEndian.AppendUint32(b, uint32(v.bits)), nil
	case 8:
		return binary.BigEndian.AppendUint64(b, v.bits), nil
	}
	if size := v.typ.lengthSize(); size != 0 {
		n := uint64(len(v.data))
		if n >= 1<<(8*size) {
			return nil, ErrValue
		}
		if v.typ.isText() && !utf8.Valid(v.data) {
			return nil, ErrUTF8
		}
		for i := size - 1; i >= 0; i-- {
			b = append(b, byte(n>>(8*i)))
		}
		return append(b, v.data...), nil
	}
	if depth++; depth > MaxDepth {
		return nil, ErrLimit
	}
	if v.typ == TypeMap {
		if len(v.params) > maxEntries {
			return nil, ErrValue
		}
		return appendParams(binary.BigEndian.AppendUint16(b, uint16(len(v.params))), v.params, depth)
	}
	count := uint64(len(v.elems))
	if v.elem == TypeNull {
		count = v.bits
	}
	if v.typ != TypeArray || v.elem > TypeMap || count > maxElements {
		return nil, ErrValue
	}
	b = binary.BigEndian.AppendUint16(b, uint16(v.elem)<<12|uint16(count))
	var err error
	for _, e := range v.elems {
		if e.typ != v.elem {
			return nil, ErrValue
		}
		if b, err = e.append(b, depth); err != nil {
			return nil, err
		}
	}
	return b, nil
}

type decoder struct{ data []byte }

func (d *decoder) take(n uint64) ([]byte, error) {
	if n > uint64(len(d.data)) {
		return nil, ErrPayload
	}
	b := d.data[:n:n]
	d.data = d.data[n:]
	return b, nil
}

func (d *decoder) uint(size int) (uint64, error) {
	b, err := d.take(uint64(size))
	var v uint64
	for _, c := range b {
		v = v<<8 | uint64(c)
	}
	return v, err
}

// params decodes count parameters, or all the remaining ones if it is negative.
func (d *decoder) params(count, depth int) ([]Param, error) {
	var seen idSet
	var params []Param
	for i := 0; i != count && (count >= 0 || len(d.data) > 0); i++ {
		key, err := d.uint(2)
		if err != nil {
			return nil, err
		}
		id := uint16(key & 0xFFF)
		if !seen.add(id) {
			return nil, ErrDuplicate
		}
		v, err := d.value(Type(key>>12), depth)
		if err != nil {
			return nil, err
		}
		params = append(params, Param{ID: id, Value: v})
	}
	return params, nil
}

func (d *decoder) value(t Type, depth int) (Value, error) {
	v := Value{typ: t}
	var err error
	if size := t.fixedSize(); size >= 0 {
		v.bits, err = d.uint(size)
		if err == nil && t == TypeBool && v.bits > 1 {
			err = ErrBool
		}
		return v, err
	}
	if size := t.lengthSize(); size != 0 {
		n, err := d.uint(size)
		if err != nil {
			return v, err
		}
		if v.data, err = d.take(n); err != nil {
			return v, err
		}
		if t.isText() && !utf8.Valid(v.data) {
			return v, ErrUTF8
		}
		return v, nil
	}
	head, err := d.uint(2)
	if err != nil {
		return v, err
	}
	if depth++; depth > MaxDepth {
		return v, ErrLimit
	}
	if t == TypeMap {
		v.params, err = d.params(int(head), depth)
		return v, err
	}
	v.elem = Type(head >> 12)
	count := head & 0xFFF
	if v.elem == TypeNull {
		v.bits = count // the elements occupy no bytes: do not allocate them
		return v, nil
	}
	for ; count > 0; count-- {
		e, err := d.value(v.elem, depth)
		if err != nil {
			return v, err
		}
		v.elems = append(v.elems, e)
	}
	return v, nil
}
