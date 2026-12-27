#include "database.hpp"
#include <charconv>
#include <limits>
#include <thread>
#include <unordered_set>
#include <algorithms>

void Database::set(const std::string& key, const std::string& value) {
    data_.insert_or_assign(key, value);
    expirations_.erase(key);
}

std::optional<std::string> Database::get(const std::string& key) {
    purge_if_expired(key);
    auto it = data_.find(key);
    if (it == data_.end()) {
        return std::nullopt;
    }

    return it -> second;
}

std::size_t Database::erase(const std::string& key) {
    if (purge_if_expired(key) == true) {
        return 0;
    };
   auto deleted = data_.erase(key);
   expirations_.erase(key);
   return deleted;
}

IntegerResult Database::increment(const std::string& key) {
    purge_if_expired(key);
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
    purge_if_expired(key);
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

 bool Database::exists(const std::string& key) {
    purge_if_expired(key);

     auto it = data_.find(key);
     if (it != data_.end()) {
         return true;
     }
     else{
         return false;
     }
}

ValueType Database::type(const std::string& key) {
    if (exists(key)) {
        return ValueType::String;
    }
    else{
        return ValueType::None;
    }
}

std::vector<std::optional<std::string>> Database::get_many(const std::vector<std::string>& keys) {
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

bool Database::expire(const std::string& key, std::int64_t seconds) {
    auto it = data_.find(key);

    if (it == data_.end()) {
        return false;
    }

    auto expiration_it = expirations_.find(key);
    auto now = std::chrono::steady_clock::now();

    if (expiration_it != expirations_.end() && expiration_it -> second <= now) {
        data_.erase(it);
        expirations_.erase(expiration_it);
        return false;
    }

    if (seconds <= 0) {
        data_.erase(it);

        if (expiration_it != expirations_.end()) {
            expirations_.erase(expiration_it);
        }

        return true;
    }
    expirations_.insert_or_assign(key, now + std::chrono::seconds(seconds));
    return true;
}

std::int64_t Database::ttl(const std::string& key) {
    auto it = data_.find(key);

    if (it == data_.end()) {
        return -2;
    }
    auto expiration_it = expirations_.find(key);

    if (expiration_it == expirations_.end()) {
        return -1;
    }
    
    auto deadline = expiration_it -> second;
    auto now = std::chrono::steady_clock::now();

    if (deadline <= now) {
        data_.erase(it);
        expirations_.erase(expiration_it);
        return -2;
    }

    auto remaining = deadline - now;
    return std::chrono::duration_cast<std::chrono::seconds>(remaining).count();
}

bool Database::persist(const std::string& key) {
    auto it = data_.find(key);

    if (it == data_.end()) {
        return false;
    }
    auto expiration_it = expirations_.find(key);

    if (expiration_it == expirations_.end()) {
        return false;
    }
    auto now = std::chrono::steady_clock::now();

    if (expiration_it -> second <= now) {
        data_.erase(it);
        expirations_.erase(expiration_it);
        return false;
    }

    expirations_.erase(expiration_it);
    return true;
}

bool Database::purge_if_expired(const std::string& key) {
    auto it = expirations_.find(key);
    if (it == expirations_.end()) {
        return false;
    }
    auto deadline = it -> second;
    auto now = std::chrono::steady_clock::now();

    if (deadline <= now) {
        data_.erase(key);
        expirations_.erase(it);
        return true;
    }

    return false;
}

std::vector<SnapshotEntry> Database::snapshot_entries() {
    std::vector<SnapshotEntry> entries;

    auto steady_now = std::chrono::steady_clock::now();
    auto system_now = std::chrono::system_clock::now();

    for (auto it = data_.begin(); it != data_.end();) {
        const auto& key = it->first;
        const auto& value = it->second;

        auto expiration_it = expirations_.find(key);

        if (expiration_it == expirations_.end()) {
            entries.push_back({key, value, std::nullopt});
        }
        else {
            if (expiration_it->second <= steady_now) {
                expirations_.erase(expiration_it);
                it = data_.erase(it);
                continue;
            }

            auto remaining = expiration_it->second - steady_now;
            auto expiry_system = system_now + remaining;

            auto unix_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                            expiry_system.time_since_epoch()).count();

            entries.push_back({
                key,
                value,
                static_cast<std::uint64_t>(unix_ms)
            });
        }
        ++it;
    }
    return entries;
}

bool Database::restore(const std::vector<SnapshotEntry>& entries) {
    std::unordered_map<std::string, std::string> restored_data;

    std::unordered_map<std::string,std::chrono::steady_clock::time_point> restored_expirations;

    std::unordered_set<std::string> seen_keys;

    auto system_now = std::chrono::system_clock::now();
    auto steady_now = std::chrono::steady_clock::now();

    auto now_unix_ms_signed = std::chrono::duration_cast<std::chrono::milliseconds>(system_now.time_since_epoch()
                                ).count();

    if (now_unix_ms_signed < 0) {
        return false;
    }

    auto now_unix_ms = static_cast<std::uint64_t>(now_unix_ms_signed);

    auto max_remaining_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                                std::chrono::steady_clock::time_point::max() - steady_now).count();

    for (const auto& entry : entries) {
        if (!seen_keys.emplace(entry.key).second) {
            return false;
        }

        if (!entry.expires_at_unix_ms.has_value()) {
            restored_data.emplace(entry.key, entry.value);
            continue;
        }

        auto expiry = *entry.expires_at_unix_ms;

        if (expiry <= now_unix_ms) {
            continue;
        }

        auto remaining_ms = expiry - now_unix_ms;

        if (remaining_ms > static_cast<std::uint64_t>(max_remaining_ms)) {
            return false;
        }

        auto remaining = std::chrono::milliseconds(remaining_ms);
        auto deadline = steady_now + remaining;

        restored_data.emplace(entry.key, entry.value);
        restored_expirations.emplace(entry.key, deadline);
    }

    data_.swap(restored_data);
    expirations_.swap(restored_expirations);

    return true;
}

std::size_t Database::active_expire(std::size_t max_checks) {
    int count = 0;
    auto deadline = std::chrono::steady_clock::now();
    std::size_t checks {0};
    std::size_t removed {0};
    auto it = expirations_.begin();
    const std::size_t checks_limit = std::min(max_checks, expirations_.size());

    if (expiration_cursor_) {
        auto cursor_it = expirations_.find(*expiration_cursor_);

        if (cursor_it != expirations_.end()) {
            it = cursor_it;
        }
    }

    for (it; it != expirations_.end() && checks < checks_limit; ) {
        ++checks;
        if (it -> second <= deadline) { 
            data_.erase(it -> first);
            it = expirations_.erase(it -> first);
            amount++;
        } else {
            ++it;
        }
        if (it == expirations_.end() && !expirations_.empty()) {
            it = expirations_.begin();
        }
        if (expirations_.empty()) {
            expiration_cursor_.reset();
        } else {
            expiration_cursor_ = it -> first;
        }
    }
}
return amount; 
