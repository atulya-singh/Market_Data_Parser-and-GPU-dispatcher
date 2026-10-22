# ITCH Market Data Parser

A small C++23 project for reading NASDAQ ITCH 5.0 data from a memory-mapped
file and decoding selected messages into aligned event records. The current
implementation decodes Add Order (`A`) and Order Executed (`E`) messages.

## Parser behavior

`parse_itch_message` parses one message beginning at its two-byte big-endian
length prefix. It returns a `ParseResult` with one of four statuses:

- `Message`: a supported message was decoded.
- `Unsupported`: the complete message was framed correctly, but its type is
  not decoded by this project.
- `Malformed`: the declared length or supported message payload is invalid.
- `Truncated`: the buffer ends before the complete declared message is present.

For supported fixed-width messages, the declared payload size must exactly
match the ITCH message definition before any fields are read. The parser also
checks Add Order side values. Fields are copied from the byte stream and
big-endian integers are decoded explicitly; parsing does not depend on the
alignment of the input buffer.

For large buffers, use `visit_itch_buffer` to process messages as they are
decoded. It does not build a vector of all messages:

```cpp
auto result = visit_itch_buffer(data, size, [](ParsedMessage&& message) {
    // Consume or move the decoded event here.
    return true; // return false to stop early
});

if (result.status == ScanStatus::Complete) {
    // The entire buffer was consumed.
}
```

`ScanResult` reports the scan status, number of bytes consumed, decoded
messages emitted, and unsupported messages skipped. A malformed or truncated
message stops scanning because its framing cannot be trusted for finding the
next message. `parse_itch_buffer` remains available as a convenience API that
collects decoded messages in a vector; it skips unsupported messages and
returns messages decoded before malformed or truncated input.

`MappedFile` maps a file read-only and releases the mapping on destruction.
The mapped bytes must outlive any parsing call that reads them.

## Parser checks

The self-contained parser checks construct ITCH frames in memory and require
no downloaded feed or third-party test framework. From the repository root:

```sh
c++ -std=c++23 Parser/parser.cpp Parser/tests/parser_tests.cpp -o /tmp/itch_parser_tests
/tmp/itch_parser_tests
```

They cover supported field decoding, unsupported types, truncated and
malformed frames, declared-length boundaries, invalid side values, streaming
multiple messages, early visitor stop, and the vector convenience API.

## Current scope

Only `A` and `E` are decoded. Other ITCH message types are counted as
unsupported and skipped based on their length prefix. This is a message
decoder, not yet a complete order-book implementation; maintaining an accurate
book requires handling the message types that add, modify, and remove orders.
