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

ParsedMessage parse_itch_message(const uint8_t* buffer, size_t buffer_len) {
    if (buffer_len < sizeof(RawItchHeader)) {
        return std::monostate{};
    }

    RawItchHeader header;
    std::memcpy(&header, buffer, sizeof(header));
    header.length = from_big_endian(header.length);

    // `length` counts every byte after itself (message_type + payload).
    const size_t declared_msg_len = sizeof(header.length) + header.length;
    if (buffer_len < declared_msg_len) {
        return std::monostate{};
    }

    const uint8_t* payload = buffer + sizeof(RawItchHeader);
    const size_t payload_len = buffer_len - sizeof(RawItchHeader);

    switch (header.message_type) {
        case 'A': {
            if (payload_len < sizeof(RawAddOrderMsg)) return std::monostate{};
            RawAddOrderMsg raw;
            std::memcpy(&raw, payload, sizeof(raw));
            return decode_add_order(raw);
        }
        case 'E': {
            if (payload_len < sizeof(RawOrderExecutedMsg)) return std::monostate{};
            RawOrderExecutedMsg raw;
            std::memcpy(&raw, payload, sizeof(raw));
            return decode_order_executed(raw);
        }
        default:
            return std::monostate{};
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

    size_t offset = 0;
    while (offset + sizeof(RawItchHeader) <= size) {
        RawItchHeader header;
        std::memcpy(&header, data + offset, sizeof(header));
        const uint16_t length = from_big_endian(header.length);

        // `length` counts bytes after the length field itself (message_type + payload).
        const size_t message_size = sizeof(header.length) + length;
        if (offset + message_size > size) {
            break; // truncated trailing message
        }

        ParsedMessage msg = parse_itch_message(data + offset, message_size);
        if (!std::holds_alternative<std::monostate>(msg)) {
            messages.push_back(std::move(msg));
        }

        offset += message_size;
    }

    return messages;
}
