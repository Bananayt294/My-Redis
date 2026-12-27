#pragma once

#include <chrono>
#include <cstdint>
#include <cstddef>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>
#include <utility>


enum class IntegerStatus {
    Success,
    NotInteger,
    OutOfRange
};

struct IntegerResult {
    IntegerStatus status;
    std::int64_t value = 0;
};

enum class ValueType {
    String,
    None
};

struct SnapshotEntry {
    std::string key;
    std::string value;
    std::optional<std::uint64_t> expires_at_unix_ms;
};

class Database {
public:
    void set(const std::string& key, const std::string& value);
    std::optional<std::string> get(const std::string& key);
    std::size_t erase(const std::string& key);

    IntegerResult increment(const std::string& key);
    IntegerResult decrement(const std::string& key);

    bool exists(const std::string& key);
    ValueType type(const std::string& key);
    std::vector<std::optional<std::string>> get_many(const std::vector<std::string>& keys);
    void set_many(const std::vector<std::pair<std::string, std::string>>& entries);
    bool expire(const std::string& key, std::int64_t seconds);
    std::int64_t ttl(const std::string& key);
    bool persist(const std::string& key);
    bool purge_if_expired(const std::string& key);
    std::vector<SnapshotEntry> snapshot_entries();
    bool restore(const std::vector<SnapshotEntry>& entries);
    std::size_t active_expire(std::size_t max_checks);
private:
    std::unordered_map<std::string, std::chrono::steady_clock::time_point> expirations_;
    std::unordered_map<std::string, std::string> data_;
    std::optional<std::string> expiration_cursor_;
};