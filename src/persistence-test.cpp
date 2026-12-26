
#include "database.hpp"
#include "persistence.hpp"

#include <cassert>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>
#include <iterator>

int main() {
    // Test 1: Integer serialization
    std::stringstream stream(
        std::ios::in | std::ios::out | std::ios::binary
    );

    const std::uint32_t original32 = 0x12345678;
    const std::uint64_t original64 = 0x0123456789ABCDEFULL;

    assert(write_u32(stream, original32));
    assert(write_u64(stream, original64));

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

    stream.seekg(0);

    std::uint32_t decoded32 = 0;
    std::uint64_t decoded64 = 0;

    assert(read_u32(stream, decoded32));
    assert(read_u64(stream, decoded64));

    assert(decoded32 == original32);
    assert(decoded64 == original64);

    std::stringstream truncated(
        std::string("\x78\x56", 2),
        std::ios::in | std::ios::binary
    );

    std::uint32_t incomplete = 123;

    assert(!read_u32(truncated, incomplete));
    assert(incomplete == 123);

    std::cout << "[PASS] Integer serialization\n";

    // Test 2: String serialization
    auto test_string = [](const std::string& original) {
        std::stringstream string_stream(
            std::ios::in | std::ios::out | std::ios::binary
        );

        assert(write_string(string_stream, original));

        string_stream.seekg(0);

        std::string decoded;

        assert(read_string(string_stream, decoded));
        assert(decoded == original);
    };

    test_string("Akash");
    test_string("");
    test_string("Hello World");
    test_string(std::string("A\0B\0C", 5));

    std::cout << "[PASS] String serialization\n";

    // Test 3: Invalid and truncated strings
    {
        std::stringstream truncated_length(
            std::string("\x05\x00", 2),
            std::ios::in | std::ios::binary
        );

        std::string result = "unchanged";

        assert(!read_string(truncated_length, result));
        assert(result == "unchanged");

        std::stringstream truncated_contents(
            std::ios::in | std::ios::out | std::ios::binary
        );

        assert(write_u32(truncated_contents, 5));

        truncated_contents.write("AB", 2);
        truncated_contents.seekg(0);

        assert(!read_string(truncated_contents, result));
        assert(result == "unchanged");

        std::stringstream oversized(
            std::ios::in | std::ios::out | std::ios::binary
        );

        assert(write_u32(oversized, 64 * 1024 * 1024 + 1));
        oversized.seekg(0);

        assert(!read_string(oversized, result));
    }

    std::cout << "[PASS] Invalid and truncated string handling\n";

    // Test 4: Snapshot creation and loading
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

        assert(std::filesystem::exists(filename));
        assert(std::filesystem::file_size(filename) > 0);

        // Open snapshot and inspect its contents
        std::ifstream in(filename, std::ios::binary);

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

            assert(static_cast<bool>(in.get(flag)));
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

        // Verify no unexpected trailing bytes
        assert(in.peek() == std::char_traits<char>::eof());

        // Verify expired entry was removed from the original database
        assert(db.ttl("expired") == -2);

        in.close();

        std::cout << "[PASS] Snapshot creation\n";
        std::cout << "[PASS] Snapshot magic identifier\n";
        std::cout << "[PASS] Snapshot entry count\n";
        std::cout << "[PASS] Snapshot key-value serialization\n";
        std::cout << "[PASS] Snapshot expiration metadata\n";
        std::cout << "[PASS] Expired entries excluded\n";
        std::cout << "[PASS] Snapshot file integrity\n";

        // Test snapshot loading
        Database restored_db;

        // Existing data should be replaced
        restored_db.set("old_key", "old_value");

        assert(load_snapshot(restored_db, filename));

        assert(!restored_db.get("old_key").has_value());

        // Verify permanent entries
        assert(restored_db.get("name") == "Akash");
        assert(restored_db.get("city") == "Bengaluru");

        // Verify expiring entry
        assert(restored_db.get("session") == "temporary");
        assert(restored_db.ttl("session") > 0);

        // Verify expired entry was not restored
        assert(!restored_db.get("expired").has_value());

        std::cout << "[PASS] Snapshot loading\n";
        std::cout << "[PASS] Database restoration\n";
        std::cout << "[PASS] Expiration restoration\n";

        // Test corrupted snapshot: invalid magic identifier

        std::ifstream source(filename, std::ios::binary);

        assert(source.is_open());

       std::string contents(
            std::istreambuf_iterator<char>{source},
            std::istreambuf_iterator<char>{}
        );

        source.close();

        assert(contents.size() >= 8);

        // Corrupt the magic identifier
        contents[0] = 'X';

        const std::string corrupt_filename = "corrupt_snapshot.rdb";

        std::ofstream corrupt_file(
            corrupt_filename,
            std::ios::binary
        );

        assert(corrupt_file.is_open());

        corrupt_file.write(
            contents.data(),
            static_cast<std::streamsize>(contents.size())
        );

        corrupt_file.close();

        // Verify failed loading doesn't modify existing data
        Database protected_db;

        protected_db.set("sentinel", "preserve_me");

        assert(!load_snapshot(protected_db, corrupt_filename));

        assert(protected_db.get("sentinel") == "preserve_me");
        assert(!protected_db.get("name").has_value());

        std::ifstream flag_source(filename, std::ios::binary);

        assert(flag_source.is_open());

        // Skip the 8-byte magic and 8-byte entry count.
        flag_source.seekg(16);

        std::string ignored_key;
        std::string ignored_value;

        assert(read_string(flag_source, ignored_key));
        assert(read_string(flag_source, ignored_value));

        // The next byte is the expiration flag.
        auto flag_position = flag_source.tellg();

        assert(flag_position != std::streampos(-1));

        flag_source.close();
        std::cout << "[PASS] Corrupted magic identifier rejection\n";
        std::cout << "[PASS] Database unchanged after failed loading\n";

        std::filesystem::remove(corrupt_filename, ec);

        std::ifstream valid_source(filename, std::ios::binary);

        assert(valid_source.is_open());

        std::string valid_contents(
            std::istreambuf_iterator<char>{valid_source},
            std::istreambuf_iterator<char>{}
        );

        assert(valid_contents.size() > 16);

        std::string truncated_contents = valid_contents;
        assert(!valid_source.bad());
        truncated_contents.resize(16);
        valid_source.close();

        const std::string truncated_filename = "truncated_snapshot.rdb";

        std::ofstream truncated_file(
            truncated_filename,
            std::ios::binary
        );

        assert(truncated_file.is_open());

        truncated_file.write(
            truncated_contents.data(),
            static_cast<std::streamsize>(truncated_contents.size())
        );

        truncated_file.close();
        assert(!load_snapshot(protected_db, truncated_filename));

        assert(protected_db.get("sentinel") == "preserve_me");
        assert(!protected_db.get("name").has_value());

        std::cout << "[PASS] Truncated snapshot rejection\n";
        std::cout << "[PASS] Database unchanged after truncated snapshot\n";

        std::string invalid_flag_contents = valid_contents;

        auto flag_offset = static_cast<std::size_t>(
            static_cast<std::streamoff>(flag_position)
        );

        invalid_flag_contents.at(flag_offset) = 2;

        const std::string invalid_flag_filename = "invalid_flag_snapshot.rdb";

        std::ofstream invalid_flag_file(
            invalid_flag_filename,
            std::ios::binary
        );

        assert(invalid_flag_file.is_open());

        invalid_flag_file.write(
            invalid_flag_contents.data(),
            static_cast<std::streamsize>(invalid_flag_contents.size())
        );

        invalid_flag_file.close();

        assert(!load_snapshot(protected_db, invalid_flag_filename));

        assert(protected_db.get("sentinel") == "preserve_me");
        assert(!protected_db.get("name").has_value());

        std::cout << "[PASS] Invalid expiration flag rejection\n";
        std::cout << "[PASS] Database unchanged after invalid flag\n";

        // Test corrupted snapshot: unexpected trailing bytes

        std::string trailing_contents = valid_contents;

        // Append unexpected data
        trailing_contents.push_back('X');

        const std::string trailing_filename = "trailing_snapshot.rdb";

        std::ofstream trailing_file(
            trailing_filename,
            std::ios::binary
        );

        assert(trailing_file.is_open());

        trailing_file.write(
            trailing_contents.data(),
            static_cast<std::streamsize>(trailing_contents.size())
        );

        trailing_file.close();

        // Verify that loading fails
        assert(!load_snapshot(protected_db, trailing_filename));

        // Verify existing database remains unchanged
        assert(protected_db.get("sentinel") == "preserve_me");
        assert(!protected_db.get("name").has_value());

        std::cout << "[PASS] Trailing bytes rejection\n";
        std::cout << "[PASS] Database unchanged after trailing bytes\n";
    {
        const std::filesystem::path test_directory = "snapshot_failure_test_dir";
        const std::filesystem::path filename = test_directory / "snapshot.rdb";
        const std::string temp_filename = filename.string() + ".tmp";

        std::error_code ec;

        std::filesystem::remove_all(test_directory, ec);
        assert(!ec);
        assert(!std::filesystem::exists(test_directory));

        Database db;

        db.set("Name", "Joe");
        db.set("City", "Miami");
        
        assert(!save_snapshot(db, filename.string()));
        assert(!std::filesystem::exists(filename));
        assert(!std::filesystem::exists(temp_filename));

        assert(db.get("Name") == "Joe");
        assert(db.get("City") == "Miami");

        std::cout << "[PASS] Snapshot write failure handling\n";
        std::cout << "[PASS] No incomplete snapshot created\n";
        std::cout << "[PASS] Database unchanged after failed saving\n";

        std::filesystem::remove_all(test_directory, ec);
        assert(!ec);
    }
        // Clean up
        std::filesystem::remove(trailing_filename, ec);
        std::filesystem::remove(invalid_flag_filename, ec);
        std::filesystem::remove(truncated_filename, ec);
        std::filesystem::remove(filename, ec);
        std::filesystem::remove(filename + ".tmp", ec);
    }

    std::cout << "\nAll persistence tests passed!\n";

    return 0;
}
