
#pragma once
#include "ItchMessage.hpp"
#include "GpuOrder.hpp"
#include <cstdint>
#include <cstddef>
#include <string>
#include <type_traits>
#include <variant>
#include <vector>
#include <utility>

using ParsedMessage = std::variant<std::monostate, GpuOrder, GpuOrderExecution>;

enum class ParseStatus {
    Message,
    Unsupported,
    Malformed,
    Truncated
};

// `bytes_consumed` is nonzero only when a complete, framed message was
// available. Unsupported messages are complete and can safely be skipped.
struct ParseResult {
    ParseStatus status = ParseStatus::Truncated;
    size_t bytes_consumed = 0;
    ParsedMessage message{};
};

enum class ScanStatus {
    Complete,
    Malformed,
    Truncated,
    VisitorStopped
};

struct ScanResult {
    ScanStatus status = ScanStatus::Complete;
    size_t bytes_consumed = 0;
    size_t messages_emitted = 0;
    size_t unsupported_messages = 0;
};

// Parses one framed ITCH 5.0 message from `buffer`, starting at its 2-byte
// length prefix. Message length is checked before any payload is decoded.
ParseResult parse_itch_message(const uint8_t* buffer, size_t buffer_len);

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

// Walks a buffer without retaining messages. The visitor receives each
// decoded message and returns false to stop scanning. Malformed or truncated
// input stops the scan and is reported with its byte offset.
ScanResult visit_itch_buffer(const uint8_t* data, size_t size,
                             void* context,
                             bool (*visitor)(void*, ParsedMessage&&));

template <typename Visitor>
ScanResult visit_itch_buffer(const uint8_t* data, size_t size, Visitor&& visitor) {
    using VisitorType = std::remove_reference_t<Visitor>;
    auto thunk = [](void* context, ParsedMessage&& message) -> bool {
        return (*static_cast<VisitorType*>(context))(std::move(message));
    };
    return visit_itch_buffer(data, size,
                             const_cast<void*>(static_cast<const void*>(&visitor)), thunk);
}

// Convenience API that retains decoded messages. Prefer visit_itch_buffer
// when processing large files to keep memory use bounded.
std::vector<ParsedMessage> parse_itch_buffer(const uint8_t* data, size_t size);
