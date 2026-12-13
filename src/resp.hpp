#pragma once

#include <string>
#include <cstddef>
#include <vector>

enum class ParseStatus {
    Complete,
    Incomplete,
    Error
};

std::size_t find_crlf(const std::string& buffer, std::size_t start);

ParseStatus parse_array_header(
    const std::string& buffer,
    std::size_t& element_count,
    std::size_t& next_pos
);

ParseStatus parse_bulk_string(
    const std::string& buffer,
    std::size_t start,
    std::string& value,
    std::size_t& next_pos
);

ParseStatus parse_command(
    const std::string& buffer,
    std::vector<std::string>& args,
    std::size_t& next_pos
);