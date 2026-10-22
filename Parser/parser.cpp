#include "ItchParser.hpp"
#include <bit>
#include <cstring>
#include <stdexcept>

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {

template <typename T>
constexpr T from_big_endian(T value) {
    if constexpr (std::endian::native == std::endian::little) {
        return std::byteswap(value);
    } else {
        return value;
    }
}

uint64_t decode_timestamp_ns(const uint8_t ts[6]) {
    uint64_t ns = 0;
    for (int i = 0; i < 6; ++i) {
        ns = (ns << 8) | ts[i];
    }
    return ns;
}

Side decode_side(char c) {
    return c == 'B' ? Side::Buy : Side::Sell;
}

GpuOrder decode_add_order(const RawAddOrderMsg& raw) {
    GpuOrder order{};
    order.order_ref_num = from_big_endian(raw.order_ref_num);
    order.timestamp_ns  = decode_timestamp_ns(raw.timestamp);
    order.shares        = from_big_endian(raw.shares);
    order.price         = from_big_endian(raw.price);
    std::memcpy(order.stock, raw.stock, sizeof(order.stock));
    order.side          = decode_side(raw.side);
    return order;
}

GpuOrderExecution decode_order_executed(const RawOrderExecutedMsg& raw) {
    GpuOrderExecution exec{};
    exec.order_ref_num   = from_big_endian(raw.order_ref_num);
    exec.match_number    = from_big_endian(raw.match_number);
    exec.timestamp_ns    = decode_timestamp_ns(raw.timestamp);
    exec.executed_shares = from_big_endian(raw.executed_shares);
    return exec;
}

} // namespace

ParseResult parse_itch_message(const uint8_t* buffer, size_t buffer_len) {
    if (buffer == nullptr) {
        return {ParseStatus::Malformed, 0, {}};
    }
    if (buffer_len < sizeof(RawItchHeader)) {
        return {ParseStatus::Truncated, 0, {}};
    }

    RawItchHeader header;
    std::memcpy(&header, buffer, sizeof(header));
    header.length = from_big_endian(header.length);

    // `length` counts every byte after itself (message_type + payload).
    if (header.length < 1) {
        return {ParseStatus::Malformed, 0, {}};
    }

    const size_t declared_msg_len = sizeof(header.length) + header.length;
    if (buffer_len < declared_msg_len) {
        return {ParseStatus::Truncated, 0, {}};
    }

    const uint8_t* payload = buffer + sizeof(RawItchHeader);
    const size_t payload_len = header.length - 1; // exclude message type

    switch (header.message_type) {
        case 'A': {
            if (payload_len != sizeof(RawAddOrderMsg)) {
                return {ParseStatus::Malformed, declared_msg_len, {}};
            }
            RawAddOrderMsg raw;
            std::memcpy(&raw, payload, sizeof(raw));
            if (raw.side != 'B' && raw.side != 'S') {
                return {ParseStatus::Malformed, declared_msg_len, {}};
            }
            return {ParseStatus::Message, declared_msg_len, decode_add_order(raw)};
        }
        case 'E': {
            if (payload_len != sizeof(RawOrderExecutedMsg)) {
                return {ParseStatus::Malformed, declared_msg_len, {}};
            }
            RawOrderExecutedMsg raw;
            std::memcpy(&raw, payload, sizeof(raw));
            return {ParseStatus::Message, declared_msg_len, decode_order_executed(raw)};
        }
        default:
            return {ParseStatus::Unsupported, declared_msg_len, {}};
    }
}

MappedFile::MappedFile(const std::string& path) {
    const int fd = ::open(path.c_str(), O_RDONLY);
    if (fd < 0) {
        throw std::runtime_error("failed to open ITCH file: " + path);
    }

    struct stat st{};
    if (::fstat(fd, &st) != 0) {
        ::close(fd);
        throw std::runtime_error("failed to stat ITCH file: " + path);
    }
    size_ = static_cast<size_t>(st.st_size);

    if (size_ == 0) {
        ::close(fd);
        return; // nothing to map; data_ stays nullptr
    }

    void* mapped = ::mmap(nullptr, size_, PROT_READ, MAP_PRIVATE, fd, 0);
    ::close(fd); // the mapping stays valid after the fd is closed
    if (mapped == MAP_FAILED) {
        throw std::runtime_error("failed to mmap ITCH file: " + path);
    }

    data_ = static_cast<uint8_t*>(mapped);
}

MappedFile::~MappedFile() {
    if (data_) {
        ::munmap(data_, size_);
    }
}

MappedFile::MappedFile(MappedFile&& other) noexcept
    : data_(other.data_), size_(other.size_) {
    other.data_ = nullptr;
    other.size_ = 0;
}

MappedFile& MappedFile::operator=(MappedFile&& other) noexcept {
    if (this != &other) {
        if (data_) {
            ::munmap(data_, size_);
        }
        data_ = other.data_;
        size_ = other.size_;
        other.data_ = nullptr;
        other.size_ = 0;
    }
    return *this;
}

std::vector<ParsedMessage> parse_itch_buffer(const uint8_t* data, size_t size) {
    std::vector<ParsedMessage> messages;
    visit_itch_buffer(data, size, [&messages](ParsedMessage&& message) {
        messages.push_back(std::move(message));
        return true;
    });
    return messages;
}

ScanResult visit_itch_buffer(const uint8_t* data, size_t size, void* context,
                             bool (*visitor)(void*, ParsedMessage&&)) {
    ScanResult result;
    if (size != 0 && data == nullptr) {
        result.status = ScanStatus::Malformed;
        return result;
    }
    if (visitor == nullptr) {
        result.status = ScanStatus::Malformed;
        return result;
    }

    size_t offset = 0;
    while (offset < size) {
        ParseResult parsed = parse_itch_message(data + offset, size - offset);
        if (parsed.status == ParseStatus::Truncated) {
            result.status = ScanStatus::Truncated;
            break;
        }
        if (parsed.status == ParseStatus::Malformed) {
            result.status = ScanStatus::Malformed;
            break;
        }

        offset += parsed.bytes_consumed;
        if (parsed.status == ParseStatus::Unsupported) {
            ++result.unsupported_messages;
            continue;
        }
        ++result.messages_emitted;
        if (!visitor(context, std::move(parsed.message))) {
            result.status = ScanStatus::VisitorStopped;
            break;
        }
    }
    result.bytes_consumed = offset;
    return result;
}
