#include "dispatcher.hpp"

#include <cstdint>
#include <limits>
#include <iostream>
#include <string>
#include <vector>
#include <cstdlib>

void expect_response(
    Database& database,
    std::string& response,
    const std::string& test_name,
    const std::vector<std::string>& args,
    const std::string& expected
) {
    dispatch_command(args, database, response);

    if (response != expected) {
        std::cerr << "[FAIL] " << test_name << '\n';
        std::cerr << "Expected: " << expected;
        std::cerr << "Received: " << response << '\n';
        std::exit(EXIT_FAILURE);
    }

    std::cout << "[PASS] " << test_name << '\n';
}

int main() {
    Database database;
    std::string response = "old response";

    // PING
    expect_response(
        database, response, "PING",
        {"PING"}, "+PONG\r\n"
    );

    expect_response(
        database, response, "PING with message",
        {"PING", "Hello"}, "$5\r\nHello\r\n"
    );

    // ECHO
    expect_response(
        database, response, "ECHO",
        {"ECHO", "Hello"}, "$5\r\nHello\r\n"
    );

    // SET
    expect_response(
        database, response, "SET",
        {"SET", "name", "Akash"}, "+OK\r\n"
    );

    // GET
    expect_response(
        database, response, "GET existing key",
        {"GET", "name"}, "$5\r\nAkash\r\n"
    );

    expect_response(
        database, response, "GET missing key",
        {"GET", "missing"}, "$-1\r\n"
    );

    // SET overwrites existing values
    expect_response(
        database, response, "SET overwrite",
        {"SET", "name", "Banana"}, "+OK\r\n"
    );

    expect_response(
        database, response, "GET overwritten key",
        {"GET", "name"}, "$6\r\nBanana\r\n"
    );

    // DEL
    expect_response(
        database, response, "DEL existing key",
        {"DEL", "name"}, ":1\r\n"
    );

    expect_response(
        database, response, "GET after DEL",
        {"GET", "name"}, "$-1\r\n"
    );

    expect_response(
        database, response, "DEL missing key",
        {"DEL", "missing"}, ":0\r\n"
    );

    // Multiple key deletion
    expect_response(
        database, response, "SET first key",
        {"SET", "a", "1"}, "+OK\r\n"
    );

    expect_response(
        database, response, "SET second key",
        {"SET", "b", "2"}, "+OK\r\n"
    );

    expect_response(
        database, response, "DEL multiple keys",
        {"DEL", "a", "b", "missing"}, ":2\r\n"
    );

    // Case insensitivity
    expect_response(
        database, response, "Lowercase PING",
        {"ping"}, "+PONG\r\n"
    );

    expect_response(
        database, response, "Mixed-case ECHO",
        {"eChO", "Test"}, "$4\r\nTest\r\n"
    );

        // INCR

    expect_response(
        database, response, "INCR missing key",
        {"INCR", "visits"}, ":1\r\n"
    );

    expect_response(
        database, response, "INCR existing key",
        {"INCR", "visits"}, ":2\r\n"
    );

    expect_response(
        database, response, "SET counter",
        {"SET", "counter", "10"}, "+OK\r\n"
    );

    expect_response(
        database, response, "INCR positive integer",
        {"INCR", "counter"}, ":11\r\n"
    );

    expect_response(
        database, response, "SET negative counter",
        {"SET", "negative", "-5"}, "+OK\r\n"
    );

    expect_response(
        database, response, "INCR negative integer",
        {"INCR", "negative"}, ":-4\r\n"
    );

    expect_response(
        database, response, "Lowercase INCR",
        {"incr", "counter"}, ":12\r\n"
    );

    expect_response(
        database, response, "SET non-integer value",
        {"SET", "score", "hello"}, "+OK\r\n"
    );

    expect_response(
        database, response, "INCR non-integer",
        {"INCR", "score"},
        "-ERR value is not an integer or out of range\r\n"
    );

    expect_response(
        database, response, "GET after invalid INCR",
        {"GET", "score"}, "$5\r\nhello\r\n"
    );

    expect_response(
        database, response, "SET decimal value",
        {"SET", "decimal", "10.5"}, "+OK\r\n"
    );

    expect_response(
        database, response, "INCR decimal",
        {"INCR", "decimal"},
        "-ERR value is not an integer or out of range\r\n"
    );

    std::string max_value =
        std::to_string(std::numeric_limits<std::int64_t>::max());

    expect_response(
        database, response, "SET maximum integer",
        {"SET", "max", max_value}, "+OK\r\n"
    );

    expect_response(
        database, response, "INCR integer overflow",
        {"INCR", "max"},
        "-ERR increment or decrement would overflow\r\n"
    );

    expect_response(
        database, response, "GET after overflow",
        {"GET", "max"},
        "$19\r\n" + max_value + "\r\n"
    );

    std::string min_value =
        std::to_string(std::numeric_limits<std::int64_t>::min());

    expect_response(
        database, response, "SET minimum integer",
        {"SET", "min", min_value}, "+OK\r\n"
    );

    expect_response(
        database, response, "INCR minimum integer",
        {"INCR", "min"},
        ":" + std::to_string(
            std::numeric_limits<std::int64_t>::min() + 1
        ) + "\r\n"
    );

    // Invalid argument counts
    expect_response(
        database, response, "SET missing argument",
        {"SET", "name"},
        "-ERR wrong number of arguments for 'set' command\r\n"
    );

    expect_response(
        database, response, "PING too many arguments",
        {"PING", "a", "b"},
        "-ERR wrong number of arguments for 'ping' command\r\n"
    );

    expect_response(
        database, response, "ECHO missing argument",
        {"ECHO"},
        "-ERR wrong number of arguments for 'echo' command\r\n"
    );

    expect_response(
        database, response, "GET missing argument",
        {"GET"},
        "-ERR wrong number of arguments for 'get' command\r\n"
    );

    expect_response(
        database, response, "DEL missing argument",
        {"DEL"},
        "-ERR wrong number of arguments for 'del' command\r\n"
    );

    // Empty and unknown commands
    expect_response(
        database, response, "Empty command",
        {},
        "-ERR empty command\r\n"
    );

    expect_response(
        database, response, "Unknown command",
        {"UNKNOWN"},
        "-ERR unknown command\r\n"
    );

        expect_response(
        database, response, "INCR missing argument",
        {"INCR"},
        "-ERR wrong number of arguments for 'incr' command\r\n"
    );

    expect_response(
        database, response, "INCR too many arguments",
        {"INCR", "visits", "extra"},
        "-ERR wrong number of arguments for 'incr' command\r\n"
    );

    // DECR

    expect_response(
        database, response, "DECR missing key",
        {"DECR", "decr_visits"}, ":-1\r\n"
    );

    expect_response(
        database, response, "DECR existing key",
        {"DECR", "decr_visits"}, ":-2\r\n"
    );

    expect_response(
        database, response, "SET decrement counter",
        {"SET", "decr_counter", "10"}, "+OK\r\n"
    );

    expect_response(
        database, response, "DECR positive integer",
        {"DECR", "decr_counter"}, ":9\r\n"
    );

    expect_response(
        database, response, "SET negative decrement counter",
        {"SET", "negative_decr", "-5"}, "+OK\r\n"
    );

    expect_response(
        database, response, "DECR negative integer",
        {"DECR", "negative_decr"}, ":-6\r\n"
    );

    expect_response(
        database, response, "DECR zero",
        {"SET", "zero_decr", "0"}, "+OK\r\n"
    );

    expect_response(
        database, response, "DECR zero value",
        {"DECR", "zero_decr"}, ":-1\r\n"
    );

    expect_response(
        database, response, "Lowercase DECR",
        {"decr", "decr_counter"}, ":8\r\n"
    );
    
    expect_response(
    database, response, "DECR non-integer",
    {"DECR", "score"},
    "-ERR value is not an integer or out of range\r\n"
);

    expect_response(
        database, response, "DECR decimal",
        {"DECR", "decimal"},
        "-ERR value is not an integer or out of range\r\n"
    );

    expect_response(
        database, response, "GET after invalid DECR",
        {"GET", "score"}, "$5\r\nhello\r\n"
    );

    expect_response(
        database, response, "SET INT64_MIN",
        {"SET", "decr_min", min_value}, "+OK\r\n"
    );

    expect_response(
        database, response, "DECR integer underflow",
        {"DECR", "decr_min"},
        "-ERR increment or decrement would overflow\r\n"
    );

    expect_response(
        database, response, "GET after underflow",
        {"GET", "decr_min"},
        "$20\r\n" + min_value + "\r\n"
    );

    expect_response(
        database, response, "DECR INT64_MAX",
        {"SET", "decr_max", max_value}, "+OK\r\n"
    );

    expect_response(
        database, response, "DECR INT64_MAX successfully",
        {"DECR", "decr_max"},
        ":" + std::to_string(
            std::numeric_limits<std::int64_t>::max() - 1
        ) + "\r\n"
    );

    expect_response(
    database, response, "DECR missing argument",
    {"DECR"},
    "-ERR wrong number of arguments for 'decr' command\r\n"
);

    expect_response(
        database, response, "DECR too many arguments",
        {"DECR", "visits", "extra"},
        "-ERR wrong number of arguments for 'decr' command\r\n"
    );
    std::cout << "\nAll dispatcher tests passed!\n";

    return 0;
}