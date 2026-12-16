#include "database.hpp"

void Database::set(const std::string& key, const std::string& value) {
    data_.insert_or_assign(key, value);
}

std::optional<std::string> Database::get(const std::string& key) const {
    auto it = data_.find(key);
    if (it == data_.end()) {
        return std::nullopt;
    }
    return it -> second;
}

std::size_t Database::erase(const std::string& key) {
   return data_.erase(key);
}