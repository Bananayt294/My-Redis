#include "resp.hpp"
#include <iostream>
#include <string>

int main() {
    std::string value;
    std::size_t next_pos = 0;

    std::string valid = "$1048576\r\n";
    std::string invalid = "$1048577\r\n";

    ParseStatus status = parse_bulk_string(valid, 0, value, next_pos);

    std::cout << "Valid bulk length: "
              << (status == ParseStatus::Incomplete ? "PASS" : "FAIL")
              << '\n';

    status = parse_bulk_string(invalid, 0, value, next_pos);

    std::cout << "Invalid bulk length: "
              << (status == ParseStatus::Error ? "PASS" : "FAIL")
              << '\n';

    std::string valid_array = "*1024\r\n";
    std::string invalid_array = "*1025\r\n";

    std::size_t element_count = 0;
    next_pos = 0;

    status = parse_array_header(valid_array, element_count, next_pos);

    std::cout << "Valid array length: "
              << (status == ParseStatus::Complete ? "PASS" : "FAIL")
              << '\n';

    status = parse_array_header(invalid_array, element_count, next_pos);

    std::cout << "Invalid array length: "
              << (status == ParseStatus::Error ? "PASS" : "FAIL")
              << '\n';
}