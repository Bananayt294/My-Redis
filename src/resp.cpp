#include "resp.hpp"

#include <charconv>
#include <system_error>
#include <utility>

constexpr std::size_t MAX_BULK_STRING_SIZE = 4 * 1024 * 1024;
constexpr std::size_t MAX_ARRAY_ELEMENTS = 4 * 1024;
constexpr std::size_t MAX_COMMAND_SIZE = 4 * 1024 * 1024;


std::size_t find_crlf(const std::string& buffer, std::size_t start)
{
    return buffer.find("\r\n", start);
}

ParseStatus parse_array_header(
    const std::string& buffer,
    std::size_t& element_count,
    std::size_t& next_pos
) {
    if (buffer.empty()) {
        return ParseStatus::Incomplete;
    }

    if (buffer[0] != '*') {
        return ParseStatus::Error;
    }

    std::size_t crlf = find_crlf(buffer, 1);

    if (crlf == std::string::npos) {
        return ParseStatus::Incomplete;
    }

    const char* start = buffer.data() + 1;
    const char* end = buffer.data() + crlf;

    if (start == end) {
        return ParseStatus::Error;
    }

    std::size_t count = 0;

    auto result = std::from_chars(start, end, count);

    if (result.ec != std::errc{} || result.ptr != end) {
        return ParseStatus::Error;
    }

    if (count > MAX_ARRAY_ELEMENTS) {
        return ParseStatus::Error;
    }

    element_count = count;
    next_pos = crlf + 2;

    return ParseStatus::Complete;
}

ParseStatus parse_bulk_string(
    const std::string& buffer,
    std::size_t start,
    std::string& value,
    std::size_t& next_pos
) {
    if (start >= buffer.size()) {
        return ParseStatus::Incomplete;
    }

    if (buffer[start] != '$') {
        return ParseStatus::Error;
    }

    std::size_t crlf = find_crlf(buffer, start + 1);

    if (crlf == std::string::npos) {
        return ParseStatus::Incomplete;
    }

    const char* length_start = buffer.data() + start + 1;
    const char* length_end = buffer.data() + crlf;

    if (length_start == length_end) {
        return ParseStatus::Error;
    }

    std::size_t count = 0;

    auto result = std::from_chars(length_start, length_end, count);

    if (result.ec != std::errc{} || result.ptr != length_end) {
        return ParseStatus::Error;
    }

    std::size_t payload_start = crlf + 2;

    if (count > MAX_BULK_STRING_SIZE){
        return ParseStatus::Error;
    }

    if (count > buffer.size() - payload_start) {
        return ParseStatus::Incomplete;
    }

    std::size_t terminator_pos = payload_start + count;

    if (buffer.size() - terminator_pos < 2) {
        return ParseStatus::Incomplete;
    }

    if (buffer[terminator_pos] != '\r' ||
        buffer[terminator_pos + 1] != '\n') {
        return ParseStatus::Error;
    }

    value = buffer.substr(payload_start, count);

    next_pos = terminator_pos + 2;

    return ParseStatus::Complete;
}

ParseStatus parse_command(
    const std::string& buffer,
    std::vector<std::string>& args,
    std::size_t& next_pos
) {
    std::size_t element_count = 0;
    std::size_t current_pos = 0;

    ParseStatus status = parse_array_header(
        buffer, element_count, current_pos
    );

    if (status != ParseStatus::Complete) {
        return status;
    }


    std::vector<std::string> temp_args;

    for (std::size_t i = 0; i < element_count; i++) {
        std::string value;
        std::size_t bulk_next_pos = 0;

        status = parse_bulk_string(
            buffer, current_pos, value, bulk_next_pos
        );

        if (status != ParseStatus::Complete) {
            return status;
        }

        if (bulk_next_pos > MAX_COMMAND_SIZE) {
            return ParseStatus::Error;
        }

        temp_args.push_back(std::move(value));
        current_pos = bulk_next_pos;
    }

    args = std::move(temp_args);
    next_pos = current_pos;

    return ParseStatus::Complete;
}