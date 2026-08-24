
#pragma once
#include <cstdint>

enum class Side : uint8_t {
    Buy,
    Sell
};

// GPU-friendly representation of an ITCH Add Order message.
// Naturally aligned (no packing) for efficient device-side access,
// decoded from RawAddOrderMsg (ItchMessage.hpp).
struct alignas(64) GpuOrder {
    uint64_t order_ref_num;
    uint64_t timestamp_ns;
    uint32_t shares;
    uint32_t price;
    char     stock[8];
    Side     side;
};

// GPU-friendly representation of an ITCH Order Executed message,
// decoded from RawOrderExecutedMsg (ItchMessage.hpp).
struct alignas(64) GpuOrderExecution {
    uint64_t order_ref_num;
    uint64_t match_number;
    uint64_t timestamp_ns;
    uint32_t executed_shares;
};
