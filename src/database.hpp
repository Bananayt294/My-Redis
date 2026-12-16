#pragma once

#include <string>
#include <unordered_map>
#include <optional>
#include <cstddef>

class Database {
public:
    void set(const std::string& key, const std::string& value);

    std::optional<std::string> get(const std::string& key) const;

    std::size_t erase(const std::string& key);

private:
    std::unordered_map<std::string, std::string> data_;
};