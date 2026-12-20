#pragma once

#include <cstdint>
#include <cstddef>
#include <optional>
#include <string>
#include <unordered_map>

enum class IncrementStatus {
    Success,
    NotInteger,
    Overflow
};

struct IncrementResult {
    IncrementStatus status;
    std::int64_t value = 0;
};

class Database {
public:
    void set(const std::string& key, const std::string& value);
    std::optional<std::string> get(const std::string& key) const;
    std::size_t erase(const std::string& key);

    IncrementResult increment(const std::string& key);

private:
    std::unordered_map<std::string, std::string> data_;
};