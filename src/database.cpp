#include "database.hpp"
#include <charconv>
#include <limits>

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

IntegerResult Database::increment(const std::string& key) {
    auto it = data_.find(key);

    if (it == data_.end()) {
        data_.emplace(key, "1");
        return {IntegerStatus::Success, 1};
    }

    std::int64_t value = 0;

    const std::string& stored_value = it->second;

    auto [ptr, ec] = std::from_chars(
        stored_value.data(),
        stored_value.data() + stored_value.size(),
        value
    );

    if (ec != std::errc{} ||
        ptr != stored_value.data() + stored_value.size()) {
        return {IntegerStatus::NotInteger, 0};
    }

    if (value == std::numeric_limits<std::int64_t>::max()) {
        return {IntegerStatus::OutOfRange, 0};
    }

    ++value;

    it->second = std::to_string(value);

    return {IntegerStatus::Success, value};
}

IntegerResult Database::decrement(const std::string& key) {
    auto it = data_.find(key);
    
    if (it == data_.end()) {
      data_.emplace(key, "-1");
      return {IntegerStatus::Success, -1};
    }

    
    std::int64_t value = 0;

    const std::string& stored_value = it->second;

    auto [ptr, ec] = std::from_chars(
        stored_value.data(),
        stored_value.data() + stored_value.size(),
        value
    );

    if (ec != std::errc{} ||
        ptr != stored_value.data() + stored_value.size()) {
        return {IntegerStatus::NotInteger, 0};
    }

    if (value == std::numeric_limits<std::int64_t>::min()) {
        return {IntegerStatus::OutOfRange, 0};
    }

    --value;

    it->second = std::to_string(value);

    return {IntegerStatus::Success, value};
}

 bool Database::exists(const std::string& key)const {
     auto it = data_.find(key);
     if (it != data_.end()) {
         return true;
     }
     else{
         return false;
     }
}

ValueType Database::type(const std::string& key) const {
    if (exists(key)) {
        return ValueType::String;
    }
    else{
        return ValueType::None;
    }
}

std::vector<std::optional<std::string>> Database::get_many(const std::vector<std::string>& keys)const {
    std::vector<std::optional<std::string>> values;
    values.reserve(keys.size());

    for (auto& key : keys) {
        values.push_back(get(key));
    }
    return values;
}

void Database::set_many(const std::vector<std::pair<std::string, std::string>>& entries) {
    for (const auto& [key, value] : entries) {
        set(key, value);
    }
}