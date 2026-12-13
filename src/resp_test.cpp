#include "resp.hpp"
#include <iostream>
#include <vector>
#include <string>


int main() {
    std::string buffer =
        "*3\r\n"
        "$3\r\nSET\r\n"
        "$4\r\nname\r\n"
        "$6\r\nBanana\r\n";

    std::vector<std::string> args;
    std::size_t next_pos = 0;

    ParseStatus status = parse_command(buffer, args, next_pos);

    if (status != ParseStatus::Complete) {
        std::cout << "Parsing failed\n";
        return 1;
    }

    for (const auto& arg : args) {
        std::cout << arg << '\n';
    }

    std::cout << "Next position: " << next_pos << '\n';
}