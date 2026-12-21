#pragma once

#include <cstdint>
#include <cstddef>
#include <optional>
#include <string>
#include <unordered_map>

enum class IntegerStatus {
    Success,
    NotInteger,
    OutOfRange
};

struct IntegerResult {
    IntegerStatus status;
    std::int64_t value = 0;
};

class Database {
public:
    void set(const std::string& key, const std::string& value);
    std::optional<std::string> get(const std::string& key) const;
    std::size_t erase(const std::string& key);

    IntegerResult increment(const std::string& key);
    IntegerResult decrement(const std::string& key);
    bool exists(const std::string& key) const;

private:
    std::unordered_map<std::string, std::string> data_;
};