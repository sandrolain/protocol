package slime

import (
	"bytes"
	"encoding/binary"
	"encoding/hex"
	"errors"
	"hash/crc32"
	"math/rand"
	"os/exec"
	"path/filepath"
	"strings"
	"testing"
)

// TestCross compares this implementation with the C one: both must accept the
// same messages with the same content, encode them to the same bytes, and
// refuse the others for the same reason.
func TestCross(t *testing.T) {
	cc, err := exec.LookPath("cc")
	if err != nil {
		t.Skip("no C compiler available")
	}
	tool := filepath.Join(t.TempDir(), "slime_tool")
	// The Go library has no payload limit, so the C one is raised to the maximum.
	out, err := exec.Command(cc, "-std=c99", "-O1", "-g", "-DSLIME_MAX_PAYLOAD=0xFFFFFFFF",
		"-fsanitize=address,undefined", "-fno-sanitize-recover=all",
		"../c/slime.c", "../c/test/slime_tool.c", "-o", tool).CombinedOutput()
	if err != nil {
		t.Fatalf("compiling the C library: %v\n%s", err, out)
	}

	var messages [][]byte
	v := loadVectors(t)
	for _, c := range v.Valid {
		messages = append(messages, unhex(t, c.Hex))
	}
	for _, c := range v.Exchange {
		messages = append(messages, unhex(t, c.Hex))
	}
	for _, c := range v.Invalid {
		messages = append(messages, unhex(t, c.Hex))
	}
	rnd := rand.New(rand.NewSource(1))
	for i := 0; i < 20000; i++ {
		b, err := randomMessage(rnd).Encode()
		if err != nil {
			t.Fatal(err)
		}
		messages = append(messages, b, mutate(rnd, b))
	}

	var input bytes.Buffer
	for _, m := range messages {
		input.WriteString(hex.EncodeToString(m) + "\n")
	}
	cmd := exec.Command(tool)
	cmd.Stdin = &input
	var stderr bytes.Buffer
	cmd.Stderr = &stderr
	output, err := cmd.Output()
	if err != nil {
		t.Fatalf("running the C library: %v\n%s", err, stderr.String())
	}
	lines := strings.Split(strings.TrimSuffix(string(output), "\n"), "\n")
	if len(lines) != len(messages) {
		t.Fatalf("%d results for %d messages", len(lines), len(messages))
	}

	results := map[string]int{}
	checks := map[string]int{}
	for i, data := range messages {
		want := ""
		m, err := Decode(data)
		if err == nil {
			checkName := "ok"
			if checkErr := m.Check(); checkErr != nil {
				for name, e := range exchangeErrorNames {
					if errors.Is(checkErr, e) {
						checkName = name
						break
					}
				}
			}
			checks[checkName]++
			want = "ok " + hex.EncodeToString(data) + " " + dump(m) + " check=" + checkName
			results["ok"]++
		} else {
			for name, e := range errorNames {
				if errors.Is(err, e) {
					want = "error " + name
					results[name]++
				}
			}
		}
		if lines[i] != want {
			t.Fatalf("message %x\n C: %s\nGo: %s", data, lines[i], want)
		}
	}
	t.Logf("%d messages: %v; check results: %v", len(messages), results, checks)
}

func randomMessage(r *rand.Rand) *Message {
	m := &Message{Type: MessageType(r.Intn(16)), CRC: r.Intn(2) == 0, ID: randomBytes(r, 8), Schema: randomBytes(r, 8)}
	m.Params = randomParams(r, 0)
	return m
}

func randomBytes(r *rand.Rand, limit int) []byte {
	b := make([]byte, r.Intn(limit+1))
	r.Read(b)
	return b
}

func randomParams(r *rand.Rand, depth int) []Param {
	var params []Param
	id := r.Intn(8)
	for n := r.Intn(6); n > 0; n-- {
		params = append(params, Param{uint16(id), randomValue(r, Type(r.Intn(16)), depth)})
		id += 1 + r.Intn(500)
	}
	r.Shuffle(len(params), func(i, j int) { params[i], params[j] = params[j], params[i] })
	return params
}

func randomValue(r *rand.Rand, t Type, depth int) Value {
	switch t {
	case TypeNull:
		return Null()
	case TypeBool:
		return Bool(r.Intn(2) == 0)
	case TypeArray:
		if depth == MaxDepth-1 {
			return Array(TypeInt8)
		}
		elem := Type(r.Intn(16))
		var elems []Value
		for n := r.Intn(4); n > 0; n-- {
			elems = append(elems, randomValue(r, elem, depth+1))
		}
		return Array(elem, elems...)
	case TypeMap:
		if depth == MaxDepth-1 {
			return Map()
		}
		return Map(randomParams(r, depth+1)...)
	}
	if t.lengthSize() != 0 {
		if !t.isText() {
			return Binary(randomBytes(r, 20)).As(t)
		}
		var s []rune
		for n := r.Intn(8); n > 0; n-- {
			s = append(s, []rune{'a', 'è', '€', '😀', 0xD7FF, 0xE000, 0x10FFFF}[r.Intn(7)])
		}
		return Text(string(s)).As(t)
	}
	v := Value{typ: t, bits: r.Uint64() >> (64 - 8*t.fixedSize())}
	return v
}

// mutate alters a message, usually fixing length and CRC so that the change
// reaches the payload decoder.
func mutate(r *rand.Rand, data []byte) []byte {
	b := bytes.Clone(data)
	for n := 1 + r.Intn(3); n > 0; n-- {
		i := r.Intn(len(b))
		switch r.Intn(4) {
		case 0:
			b[i] ^= 1 << r.Intn(8)
		case 1:
			b[i] = byte(r.Int())
		case 2:
			b = append(b[:i], b[i+1:]...)
		case 3:
			b = append(b[:i], append([]byte{byte(r.Int())}, b[i:]...)...)
		}
		if len(b) == 0 {
			return b
		}
	}
	if r.Intn(8) == 0 || len(b) < PrefixSize {
		return b
	}
	b[0] = Version<<5 | b[0]&0x1F
	overhead := PrefixSize + int(b[1]>>4) + int(b[1]&0xF)
	if b[0]&crcFlag != 0 {
		overhead += crcSize
	}
	if len(b) < overhead {
		return b
	}
	binary.BigEndian.PutUint32(b[2:], uint32(len(b)-overhead))
	if b[0]&crcFlag != 0 {
		body := b[:len(b)-crcSize]
		binary.BigEndian.PutUint32(b[len(body):], crc32.ChecksumIEEE(body))
	}
	return b
}
