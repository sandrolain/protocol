package slime_test

import (
	"fmt"

	slime "github.com/sandrolain/protocol/go"
)

func Example() {
	data, err := (&slime.Message{
		Type:   slime.Event,
		CRC:    true,
		Schema: []byte{0x00, 0x01},
		Params: []slime.Param{
			{ID: 1, Value: slime.Int16(42)},
			{ID: 2, Value: slime.Text("roof")},
		},
	}).Encode()
	if err != nil {
		panic(err)
	}

	m, err := slime.Decode(data)
	if err != nil {
		panic(err)
	}
	for _, p := range m.Params {
		if n, ok := p.Value.Int(); ok {
			fmt.Println(p.ID, n)
		}
		if s, ok := p.Value.Text(); ok {
			fmt.Println(p.ID, s)
		}
	}
	// Output:
	// 1 42
	// 2 roof
}
