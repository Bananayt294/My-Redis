#include "dispatcher.hpp"
#include "persistence.hpp"

#include <filesystem>
#include <cassert>
#include <cstdint>
#include <limits>
#include <iostream>
#include <string>
#include <vector>
#include <cstdlib>
#include <chrono>
#include <thread>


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

    std::string max_value = std::to_string(std::numeric_limits<std::int64_t>::max());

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

    database.set("username", "Akash");
    database.set("age", "17");
    database.set("empty", "");

    expect_response(
        database, response, "EXISTS existing key",
        {"EXISTS", "username"}, ":1\r\n"
    );

    expect_response(
        database, response, "EXISTS missing key",
        {"EXISTS", "missing"}, ":0\r\n"
    );

    expect_response(
        database, response, "EXISTS multiple keys",
        {"EXISTS", "username", "age", "missing"}, ":2\r\n"
    );

    expect_response(
        database, response, "EXISTS duplicate keys",
        {"EXISTS", "username", "username"}, ":2\r\n"
    );

    expect_response(
        database, response, "EXISTS empty string",
        {"EXISTS", "empty"}, ":1\r\n"
    );

    expect_response(
        database, response, "EXISTS missing arguments",
        {"EXISTS"},
        "-ERR wrong number of arguments for 'exists' command\r\n"
    );

    expect_response(
    database, response, "TYPE existing key",
    {"TYPE", "username"}, "+string\r\n"
);

    expect_response(
        database, response, "TYPE numeric string",
        {"TYPE", "age"}, "+string\r\n"
    );

    expect_response(
        database, response, "TYPE missing key",
        {"TYPE", "missing"}, "+none\r\n"
    );

    expect_response(
        database, response, "TYPE empty string",
        {"TYPE", "empty"}, "+string\r\n"
    );

    expect_response(
        database, response, "TYPE lowercase",
        {"type", "username"}, "+string\r\n"
    );

    expect_response(
        database, response, "TYPE missing arguments",
        {"TYPE"},
        "-ERR wrong number of arguments for 'type' command\r\n"
    );

    expect_response(
        database, response, "TYPE extra arguments",
        {"TYPE", "username", "age"},
        "-ERR wrong number of arguments for 'type' command\r\n"
    );

    Database batch_db;

    auto run = [&batch_db](std::vector<std::string> args) {
        std::string response;
        dispatch_command(args, batch_db, response);
        return response;
    };

    // MSET: multiple key-value pairs
    assert(run({"MSET", "a", "1", "b", "2"}) == "+OK\r\n");

    // MGET: multiple existing keys
    assert(
        run({"MGET", "a", "b"}) ==
        "*2\r\n"
        "$1\r\n1\r\n"
        "$1\r\n2\r\n"
    );

    // MGET: missing key
    assert(
        run({"MGET", "a", "missing"}) ==
        "*2\r\n"
        "$1\r\n1\r\n"
        "$-1\r\n"
    );

    // MGET: duplicate keys
    assert(
        run({"MGET", "a", "a"}) ==
        "*2\r\n"
        "$1\r\n1\r\n"
        "$1\r\n1\r\n"
    );

    // MGET: no arguments
    assert(
        run({"MGET"}) ==
        "-ERR wrong number of arguments for 'mget' command\r\n"
    );

    // MSET: single key-value pair
    assert(run({"MSET", "a", "9"}) == "+OK\r\n");
    assert(
        run({"MGET", "a"}) ==
        "*1\r\n$1\r\n9\r\n"
    );

    // MSET: odd number of arguments
    assert(
        run({"MSET", "a", "1", "b"}) ==
        "-ERR wrong number of arguments for 'mset' command\r\n"
    );

    // Invalid MSET must not modify existing values
    assert(
        run({"MGET", "a"}) ==
        "*1\r\n$1\r\n9\r\n"
    );

    // MSET: duplicate keys, last value wins
    assert(run({"MSET", "a", "first", "a", "second"}) == "+OK\r\n");
    assert(
        run({"MGET", "a"}) ==
        "*1\r\n$6\r\nsecond\r\n"
    );

    // MSET: empty value
    assert(run({"MSET", "empty", ""}) == "+OK\r\n");
    assert(
        run({"MGET", "empty"}) ==
        "*1\r\n$0\r\n\r\n"
    );

    // MSET: no arguments
    assert(
        run({"MSET"}) ==
        "-ERR wrong number of arguments for 'mset' command\r\n"
    );

    {
    Database expiration_db;

    auto run = [&expiration_db](std::vector<std::string> args) {
        std::string response;
        dispatch_command(args, expiration_db, response);
        return response;
    };

    // EXPIRE: existing key
    expiration_db.set("expire1", "hello");
    assert(run({"EXPIRE", "expire1", "60"}) == ":1\r\n");

    // EXPIRE: missing key
    assert(run({"EXPIRE", "missing", "60"}) == ":0\r\n");

    // EXPIRE: zero seconds
    expiration_db.set("expire_zero", "value");
    assert(run({"EXPIRE", "expire_zero", "0"}) == ":1\r\n");
    assert(expiration_db.get("expire_zero") == std::nullopt);

    // EXPIRE: negative seconds
    expiration_db.set("expire_negative", "value");
    assert(run({"EXPIRE", "expire_negative", "-5"}) == ":1\r\n");
    assert(expiration_db.get("expire_negative") == std::nullopt);

    // EXPIRE: invalid integer
    expiration_db.set("expire_invalid", "value");
    assert(
        run({"EXPIRE", "expire_invalid", "abc"}) ==
        "-ERR value is not an integer or out of range\r\n"
    );

    // EXPIRE: partially valid integer
    assert(
        run({"EXPIRE", "expire_invalid", "10abc"}) ==
        "-ERR value is not an integer or out of range\r\n"
    );

    // EXPIRE: incorrect argument count
    assert(
        run({"EXPIRE", "expire_invalid"}) ==
        "-ERR wrong number of arguments for 'expire' command\r\n"
    );

    // TTL: existing key without expiration
    expiration_db.set("ttl1", "hello");
    assert(run({"TTL", "ttl1"}) == ":-1\r\n");

    // TTL: missing key
    assert(run({"TTL", "missing"}) == ":-2\r\n");

    // TTL: active expiration
    expiration_db.set("ttl_active", "value");
    assert(run({"EXPIRE", "ttl_active", "60"}) == ":1\r\n");

    std::string ttl_response = run({"TTL", "ttl_active"});
    assert(ttl_response.front() == ':');

    std::int64_t remaining = std::stoll(ttl_response.substr(1));
    assert(remaining >= 0 && remaining <= 60);

    // TTL: expired key
    expiration_db.set("ttl_expired", "value");
    assert(run({"EXPIRE", "ttl_expired", "1"}) == ":1\r\n");

    std::this_thread::sleep_for(std::chrono::milliseconds(1100));

    assert(run({"TTL", "ttl_expired"}) == ":-2\r\n");

    // TTL: incorrect argument count
    assert(
        run({"TTL"}) ==
        "-ERR wrong number of arguments for 'ttl' command\r\n"
    );

    assert(
        run({"TTL", "ttl1", "extra"}) ==
        "-ERR wrong number of arguments for 'ttl' command\r\n"
    );

    // PERSIST: existing key with expiration
    expiration_db.set("persist1", "hello");
    assert(run({"EXPIRE", "persist1", "60"}) == ":1\r\n");

    assert(run({"PERSIST", "persist1"}) == ":1\r\n");
    assert(run({"TTL", "persist1"}) == ":-1\r\n");

    // Verify value is preserved
    assert(run({"GET", "persist1"}) == "$5\r\nhello\r\n");

    // PERSIST: existing key without expiration
    assert(run({"PERSIST", "persist1"}) == ":0\r\n");

    // PERSIST: missing key
    assert(run({"PERSIST", "missing"}) == ":0\r\n");

    // PERSIST: already-expired key
    expiration_db.set("persist_expired", "temporary");
    assert(run({"EXPIRE", "persist_expired", "1"}) == ":1\r\n");

    std::this_thread::sleep_for(std::chrono::milliseconds(1100));

    assert(run({"PERSIST", "persist_expired"}) == ":0\r\n");
    assert(run({"TTL", "persist_expired"}) == ":-2\r\n");

    // PERSIST: incorrect argument count
    assert(
        run({"PERSIST"}) ==
        "-ERR wrong number of arguments for 'persist' command\r\n"
    );

    assert(
        run({"PERSIST", "persist1", "extra"}) ==
        "-ERR wrong number of arguments for 'persist' command\r\n"
    );

    }

    // SAVE command tests
{
    const std::string filename = DEFAULT_SNAPSHOT_FILENAME;

    std::error_code ec;
    std::filesystem::remove(filename, ec);
    std::filesystem::remove(filename + ".tmp", ec);

    Database save_db;
    std::string response;

    save_db.set("name", "Akash");
    save_db.set("city", "Bengaluru");

    // Successful SAVE
    expect_response(
        save_db,
        response,
        "SAVE",
        {"SAVE"},
        "+OK\r\n"
    );

    assert(std::filesystem::exists(filename));
    assert(std::filesystem::file_size(filename) > 0);

    // SAVE with one extra argument
    expect_response(
        save_db,
        response,
        "SAVE with extra argument",
        {"SAVE", "extra"},
        "-ERR wrong number of arguments for 'SAVE' command\r\n"
    );

    // SAVE with multiple extra arguments
    expect_response(
        save_db,
        response,
        "SAVE with multiple extra arguments",
        {"SAVE", "extra", "another"},
        "-ERR wrong number of arguments for 'SAVE' command\r\n"
    );

    std::filesystem::remove(filename, ec);
    std::filesystem::remove(filename + ".tmp", ec);
}
    std::cout << "\nAll dispatcher tests passed!\n";

    return 0;
}