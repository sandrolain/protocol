# SLiMe for Go

Encodes and decodes messages. See [example_test.go](example_test.go) for usage.

On stream transports, read the first `PrefixSize` bytes, call `FrameSize`, check the result against your own limit and then read the rest of the message.

`Decode` verifies only the format. To also verify the exchange rules, such as a missing message ID or schema, call `Check` on the message:

```go
m, err := slime.Decode(data)
if err != nil {
	return err // discard the message
}
if err := m.Check(); err != nil {
	return err // if m is a request with an ID, respond with InvalidRequest
}
```

## Limits

- Nesting: 8 levels (`MaxDepth`)
- Payload: only the maximum of the format

## Tests

```bash
go test ./...
```

If a C compiler is available, the tests also compile the [C library](../c) and verify that the two implementations behave in the same way. The compiler can be chosen with the `CC` environment variable. To run the fuzzer:

```bash
go test -run '^$' -fuzz FuzzDecode -fuzztime 30s .
```
