#include "../ItchParser.hpp"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <utility>
#include <vector>

namespace {

int failures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "FAIL line %d: %s\n", line, expression);
        ++failures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

void append_u16(std::vector<uint8_t>& out, uint16_t value) {
    out.push_back(static_cast<uint8_t>(value >> 8));
    out.push_back(static_cast<uint8_t>(value));
}

void append_u32(std::vector<uint8_t>& out, uint32_t value) {
    out.push_back(static_cast<uint8_t>(value >> 24));
    out.push_back(static_cast<uint8_t>(value >> 16));
    out.push_back(static_cast<uint8_t>(value >> 8));
    out.push_back(static_cast<uint8_t>(value));
}

void append_u48(std::vector<uint8_t>& out, uint64_t value) {
    for (int shift = 40; shift >= 0; shift -= 8) {
        out.push_back(static_cast<uint8_t>(value >> shift));
    }
}

void append_u64(std::vector<uint8_t>& out, uint64_t value) {
    for (int shift = 56; shift >= 0; shift -= 8) {
        out.push_back(static_cast<uint8_t>(value >> shift));
    }
}

std::vector<uint8_t> make_message(char type, const std::vector<uint8_t>& payload) {
    std::vector<uint8_t> message;
    append_u16(message, static_cast<uint16_t>(payload.size() + 1));
    message.push_back(static_cast<uint8_t>(type));
    message.insert(message.end(), payload.begin(), payload.end());
    return message;
}

std::vector<uint8_t> make_add_order(char side = 'B') {
    std::vector<uint8_t> payload;
    append_u16(payload, 1);                  // stock locate
    append_u16(payload, 2);                  // tracking number
    append_u48(payload, 0x010203040506ULL);  // timestamp
    append_u64(payload, 0x0102030405060708ULL);
    payload.push_back(static_cast<uint8_t>(side));
    append_u32(payload, 900);
    const char stock[8] = {'T', 'E', 'S', 'T', ' ', ' ', ' ', ' '};
    for (char c : stock) payload.push_back(static_cast<uint8_t>(c));
    append_u32(payload, 123456);
    return make_message('A', payload);
}

std::vector<uint8_t> make_execution() {
    std::vector<uint8_t> payload;
    append_u16(payload, 3);                  // stock locate
    append_u16(payload, 4);                  // tracking number
    append_u48(payload, 0x0A0B0C0D0E0FULL);  // timestamp
    append_u64(payload, 0x1112131415161718ULL);
    append_u32(payload, 250);
    append_u64(payload, 0x2122232425262728ULL);
    return make_message('E', payload);
}

void append(std::vector<uint8_t>& destination, const std::vector<uint8_t>& source) {
    destination.insert(destination.end(), source.begin(), source.end());
}

void test_supported_messages_decode() {
    const auto add = make_add_order();
    const ParseResult add_result = parse_itch_message(add.data(), add.size());
    CHECK(add_result.status == ParseStatus::Message);
    CHECK(add_result.bytes_consumed == add.size());
    CHECK(std::holds_alternative<GpuOrder>(add_result.message));
    if (const auto* order = std::get_if<GpuOrder>(&add_result.message)) {
        CHECK(order->order_ref_num == 0x0102030405060708ULL);
        CHECK(order->timestamp_ns == 0x010203040506ULL);
        CHECK(order->shares == 900);
        CHECK(order->price == 123456);
        CHECK(order->side == Side::Buy);
        CHECK(order->stock[0] == 'T' && order->stock[3] == 'T');
    }

    const auto execution = make_execution();
    const ParseResult execution_result =
        parse_itch_message(execution.data(), execution.size());
    CHECK(execution_result.status == ParseStatus::Message);
    CHECK(execution_result.bytes_consumed == execution.size());
    CHECK(std::holds_alternative<GpuOrderExecution>(execution_result.message));
    if (const auto* decoded = std::get_if<GpuOrderExecution>(&execution_result.message)) {
        CHECK(decoded->order_ref_num == 0x1112131415161718ULL);
        CHECK(decoded->timestamp_ns == 0x0A0B0C0D0E0FULL);
        CHECK(decoded->executed_shares == 250);
        CHECK(decoded->match_number == 0x2122232425262728ULL);
    }
}

void test_unsupported_and_truncated_messages() {
    const auto unsupported = make_message('Z', {1, 2, 3});
    const ParseResult unsupported_result =
        parse_itch_message(unsupported.data(), unsupported.size());
    CHECK(unsupported_result.status == ParseStatus::Unsupported);
    CHECK(unsupported_result.bytes_consumed == unsupported.size());

    CHECK(parse_itch_message(nullptr, 0).status == ParseStatus::Malformed);
    const uint8_t one_byte[] = {0};
    CHECK(parse_itch_message(one_byte, sizeof(one_byte)).status == ParseStatus::Truncated);

    const uint8_t truncated_header[] = {0, 4, 'Z', 1};
    CHECK(parse_itch_message(truncated_header, sizeof(truncated_header)).status ==
          ParseStatus::Truncated);

    const uint8_t truncated_payload[] = {0, 37, 'A', 0};
    CHECK(parse_itch_message(truncated_payload, sizeof(truncated_payload)).status ==
          ParseStatus::Truncated);
}

void test_malformed_messages_do_not_read_into_next_frame() {
    const uint8_t zero_length[] = {0, 0, 'A'};
    CHECK(parse_itch_message(zero_length, sizeof(zero_length)).status ==
          ParseStatus::Malformed);

    const uint8_t short_add[] = {0, 2, 'A', 0};
    CHECK(parse_itch_message(short_add, sizeof(short_add)).status == ParseStatus::Malformed);

    const uint8_t long_add[] = {0, 38, 'A'};
    CHECK(parse_itch_message(long_add, sizeof(long_add)).status == ParseStatus::Truncated);

    const auto invalid_side = make_add_order('X');
    CHECK(parse_itch_message(invalid_side.data(), invalid_side.size()).status ==
          ParseStatus::Malformed);

    // The next valid message must not make a short first frame look valid.
    std::vector<uint8_t> adjacent = {0, 2, 'A', 0};
    const auto valid = make_add_order();
    append(adjacent, valid);
    const ParseResult first = parse_itch_message(adjacent.data(), adjacent.size());
    CHECK(first.status == ParseStatus::Malformed);
    CHECK(first.bytes_consumed == 4);
}

void test_streaming_multiple_messages_and_unsupported_count() {
    std::vector<uint8_t> buffer;
    const auto add = make_add_order();
    const auto unsupported = make_message('Z', {9, 8});
    const auto execution = make_execution();
    append(buffer, add);
    append(buffer, unsupported);
    append(buffer, execution);

    size_t seen = 0;
    const ScanResult result = visit_itch_buffer(
        buffer.data(), buffer.size(), [&seen](ParsedMessage&&) {
            ++seen;
            return true;
        });
    CHECK(result.status == ScanStatus::Complete);
    CHECK(result.bytes_consumed == buffer.size());
    CHECK(result.messages_emitted == 2);
    CHECK(result.unsupported_messages == 1);
    CHECK(seen == 2);
}

void test_streaming_stops_and_reports_bad_tail() {
    std::vector<uint8_t> two_messages;
    const auto add = make_add_order();
    append(two_messages, add);
    append(two_messages, make_execution());

    size_t seen = 0;
    const ScanResult stopped = visit_itch_buffer(
        two_messages.data(), two_messages.size(), [&seen](ParsedMessage&&) {
            ++seen;
            return false;
        });
    CHECK(stopped.status == ScanStatus::VisitorStopped);
    CHECK(stopped.bytes_consumed == add.size());
    CHECK(stopped.messages_emitted == 1);
    CHECK(seen == 1);

    std::vector<uint8_t> malformed_tail = add;
    malformed_tail.push_back(0);
    const ScanResult truncated = visit_itch_buffer(
        malformed_tail.data(), malformed_tail.size(), [](ParsedMessage&&) { return true; });
    CHECK(truncated.status == ScanStatus::Truncated);
    CHECK(truncated.bytes_consumed == add.size());

    std::vector<uint8_t> malformed = {0, 2, 'A', 0};
    append(malformed, add);
    const ScanResult bad =
        visit_itch_buffer(malformed.data(), malformed.size(), [](ParsedMessage&&) { return true; });
    CHECK(bad.status == ScanStatus::Malformed);
    CHECK(bad.bytes_consumed == 0);
    CHECK(bad.messages_emitted == 0);
}

void test_vector_api_collects_supported_messages() {
    std::vector<uint8_t> buffer;
    append(buffer, make_add_order());
    append(buffer, make_message('Z', {}));
    append(buffer, make_execution());
    const auto messages = parse_itch_buffer(buffer.data(), buffer.size());
    CHECK(messages.size() == 2);
    CHECK(std::holds_alternative<GpuOrder>(messages[0]));
    CHECK(std::holds_alternative<GpuOrderExecution>(messages[1]));
}

} // namespace

int main() {
    test_supported_messages_decode();
    test_unsupported_and_truncated_messages();
    test_malformed_messages_do_not_read_into_next_frame();
    test_streaming_multiple_messages_and_unsupported_count();
    test_streaming_stops_and_reports_bad_tail();
    test_vector_api_collects_supported_messages();

    if (failures != 0) {
        std::fprintf(stderr, "%d parser check(s) failed\n", failures);
        return EXIT_FAILURE;
    }
    std::puts("All parser checks passed");
    return EXIT_SUCCESS;
}
