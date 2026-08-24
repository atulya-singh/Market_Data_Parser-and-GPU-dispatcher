
#pragma once
#include "ItchMessage.hpp"
#include "GpuOrder.hpp"
#include <cstdint>
#include <cstddef>
#include <string>
#include <variant>
#include <vector>

using ParsedMessage = std::variant<std::monostate, GpuOrder, GpuOrderExecution>;

// Parses one ITCH 5.0 message from `buffer`, starting at the 2-byte
// length prefix (RawItchHeader). Returns std::monostate if the buffer
// is too short for the declared message length or the message type
// isn't one we handle yet.
ParsedMessage parse_itch_message(const uint8_t* buffer, size_t buffer_len);

// Memory-maps an ITCH 5.0 file read-only. The OS pages the file's bytes
// in on demand as they're touched, so opening one doesn't copy it into
// process memory up front. Move-only; unmaps on destruction.
class MappedFile {
public:
    explicit MappedFile(const std::string& path);
    ~MappedFile();

    MappedFile(const MappedFile&) = delete;
    MappedFile& operator=(const MappedFile&) = delete;
    MappedFile(MappedFile&& other) noexcept;
    MappedFile& operator=(MappedFile&& other) noexcept;

    const uint8_t* data() const { return data_; }
    size_t size() const { return size_; }

private:
    uint8_t* data_ = nullptr;
    size_t size_ = 0;
};

// Walks a fully-loaded ITCH 5.0 byte buffer front to back, parsing every
// message it contains (each message's length prefix tells us where the
// next one starts). Unhandled message types are skipped rather than
// stopping the scan.
std::vector<ParsedMessage> parse_itch_buffer(const uint8_t* data, size_t size);
