
#pragma once
#include <cstdint>
#include <bit>

#pragma pack(push, 1)
struct RawItchHeader {
    uint16_t length;      
    char     message_type;
};

// NASDAQ ITCH 5.0: Add Order Message ('A') - 36 bytes payload
struct RawAddOrderMsg {
    uint16_t stock_locate;
    uint16_t tracking_number;
    uint8_t  timestamp[6]; 
    uint64_t order_ref_num;
    char     side;        
    uint32_t shares;
    char     stock[8];     
    uint32_t price;        
};

// NASDAQ ITCH 5.0: Order Executed Message ('E') - 31 bytes payload
struct RawOrderExecutedMsg {
    uint16_t stock_locate;
    uint16_t tracking_number;
    uint8_t  timestamp[6];
    uint64_t order_ref_num;
    uint32_t executed_shares;
    uint64_t match_number;
};
#pragma pack(pop)