#include "database.hpp"
#include "persistence.hpp"

#include <cassert>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <thread>
#include <unordered_map>

int main() {
    std::stringstream stream(
        std::ios::in | std::ios::out | std::ios::binary
    );

    const std::uint32_t original32 = 0x12345678;
    const std::uint64_t original64 = 0x0123456789ABCDEFULL;

    // Write integers
    assert(write_u32(stream, original32));
    assert(write_u64(stream, original64));

    // Verify little-endian encoding
    const std::string raw = stream.str();

    const unsigned char expected[] = {
        0x78, 0x56, 0x34, 0x12,
        0xEF, 0xCD, 0xAB, 0x89,
        0x67, 0x45, 0x23, 0x01
    };

    assert(raw.size() == sizeof(expected));

    for (std::size_t i = 0; i < sizeof(expected); i++) {
        assert(static_cast<unsigned char>(raw[i]) == expected[i]);
    }

    // Return to beginning of stream
    stream.seekg(0);

    // Read integers
    std::uint32_t decoded32 = 0;
    std::uint64_t decoded64 = 0;

    assert(read_u32(stream, decoded32));
    assert(read_u64(stream, decoded64));

    // Verify reconstructed values
    assert(decoded32 == original32);
    assert(decoded64 == original64);

    // Test truncated input
    std::stringstream truncated(
        std::string("\x78\x56", 2),
        std::ios::in | std::ios::binary
    );

    std::uint32_t incomplete = 123;

    assert(!read_u32(truncated, incomplete));
    assert(incomplete == 123);

    {
    auto test_string = [](const std::string& original) {
        std::stringstream stream(
            std::ios::in | std::ios::out | std::ios::binary
        );

        assert(write_string(stream, original));

        stream.seekg(0);

        std::string decoded;

        assert(read_string(stream, decoded));
        assert(decoded == original);
    };

    // Normal string
    test_string("Akash");

    // Empty string
    test_string("");

    // String containing spaces
    test_string("Hello World");

    // String containing embedded null bytes
    test_string(std::string("A\0B\0C", 5));
}   
    
    {
    // Truncated length prefix
    std::stringstream truncated_length(
        std::string("\x05\x00", 2),
        std::ios::in | std::ios::binary
    );

    std::string result = "unchanged";

    assert(!read_string(truncated_length, result));
    assert(result == "unchanged");

    // Truncated string contents
    std::stringstream truncated_contents(
        std::ios::in | std::ios::out | std::ios::binary
    );

    assert(write_u32(truncated_contents, 5));

    truncated_contents.write("AB", 2);
    truncated_contents.seekg(0);

    assert(!read_string(truncated_contents, result));
    assert(result == "unchanged");

    // Length exceeds the 64 MiB limit
    std::stringstream oversized(
        std::ios::in | std::ios::out | std::ios::binary
    );

    assert(write_u32(oversized, 64 * 1024 * 1024 + 1));
    oversized.seekg(0);

    assert(!read_string(oversized, result));
}

    {
    const std::string filename = "snapshot_test.rdb";

    std::error_code ec;
    std::filesystem::remove(filename, ec);
    std::filesystem::remove(filename + ".tmp", ec);

    Database db;

    // Permanent entries
    db.set("name", "Akash");
    db.set("city", "Bengaluru");

    // Entry with active expiration
    db.set("session", "temporary");
    assert(db.expire("session", 60));

    // Entry that will expire
    db.set("expired", "should_not_be_saved");
    assert(db.expire("expired", 1));

    std::this_thread::sleep_for(std::chrono::milliseconds(1100));

    // Save snapshot
    assert(save_snapshot(db, filename));

    // Verify file exists
    assert(std::filesystem::exists(filename));

    // Verify file is not empty
    assert(std::filesystem::file_size(filename) > 0);

    // Open snapshot
    std::ifstream in(
        filename,
        std::ios::binary
    );

    assert(in.is_open());

    // Verify magic identifier
    char magic[8];

    in.read(magic, sizeof(magic));

    assert(in.gcount() == 8);
    assert(std::string(magic, 8) == "MYRDB001");

    // Verify entry count
    std::uint64_t entry_count = 0;

    assert(read_u64(in, entry_count));
    assert(entry_count == 3);

    std::unordered_map<std::string, std::string> saved_values;
    std::unordered_map<std::string, bool> expiration_flags;

    std::uint64_t session_expiry = 0;

    // Read and verify every serialized entry
    for (std::uint64_t i = 0; i < entry_count; i++) {
        std::string key;
        std::string value;

        assert(read_string(in, key));
        assert(read_string(in, value));

        char flag = -1;

        in.get(flag);

        assert(in.good());
        assert(flag == 0 || flag == 1);

        expiration_flags[key] = (flag == 1);

        if (flag == 1) {
            std::uint64_t expires_at = 0;

            assert(read_u64(in, expires_at));

            if (key == "session") {
                session_expiry = expires_at;
            }
        }

        saved_values[key] = value;
    }

    // Verify saved values
    assert(saved_values.size() == 3);

    assert(saved_values.at("name") == "Akash");
    assert(saved_values.at("city") == "Bengaluru");
    assert(saved_values.at("session") == "temporary");

    // Verify expiration metadata
    assert(!expiration_flags.at("name"));
    assert(!expiration_flags.at("city"));
    assert(expiration_flags.at("session"));

    // Verify expiration timestamp is in the future
    auto now_ms =
        std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::system_clock::now().time_since_epoch()
        ).count();

    assert(session_expiry > static_cast<std::uint64_t>(now_ms));

    // Verify expired entry was excluded
    assert(saved_values.find("expired") == saved_values.end());

    // Verify snapshot has no unexpected trailing bytes
    assert(in.peek() == std::char_traits<char>::eof());

    // Verify expired entry was removed from the database
    assert(db.ttl("expired") == -2);

    std::cout << "[PASS] Snapshot creation\n";
    std::cout << "[PASS] Snapshot magic identifier\n";
    std::cout << "[PASS] Snapshot entry count\n";
    std::cout << "[PASS] Snapshot key-value serialization\n";
    std::cout << "[PASS] Snapshot expiration metadata\n";
    std::cout << "[PASS] Expired entries excluded\n";
    std::cout << "[PASS] Snapshot file integrity\n";

    in.close();

    std::filesystem::remove(filename, ec);
}

    std::cout << "All persistence tests passed!\n";

    return 0;
}