
#include "database.hpp"

#include <iostream>
#include <cassert>
#include <string>
#include <limits>
#include <cstdint>
#include <thread>

int main() {
    Database db;

    std::string name = "Name";
    std::string value = "Akash";

    // CRUD tests

    db.set(name, value);

    auto result = db.get(name);

    assert(result.has_value());
    assert(*result == "Akash");

    auto missing = db.get("NA");

    assert(!missing.has_value());

    value = "John";
    db.set(name, value);

    auto updated = db.get(name);

    assert(updated.has_value());
    assert(*updated == "John");

    assert(db.erase(name) == 1);
    assert(!db.get(name).has_value());

    assert(db.erase(name) == 0);

    db.set("empty", "");

    auto empty = db.get("empty");

    assert(empty.has_value());
    assert(empty->empty());

    IntegerResult arithmetic_result{};

    auto stored = db.get(name);

    // INCR tests

    value = "10";
    db.set(name, value);

    arithmetic_result = db.increment(name);

    assert(arithmetic_result.status == IntegerStatus::Success);
    assert(arithmetic_result.value == 11);

    stored = db.get(name);
    assert(stored.has_value());
    assert(*stored == "11");

    value = "-5";
    db.set(name, value);

    arithmetic_result = db.increment(name);

    assert(arithmetic_result.status == IntegerStatus::Success);
    assert(arithmetic_result.value == -4);

    stored = db.get(name);
    assert(stored.has_value());
    assert(*stored == "-4");

    value = "hello";
    db.set(name, value);

    arithmetic_result = db.increment(name);

    assert(arithmetic_result.status == IntegerStatus::NotInteger);

    stored = db.get(name);
    assert(stored.has_value());
    assert(*stored == "hello");

    value = "10.5";
    db.set(name, value);

    arithmetic_result = db.increment(name);

    assert(arithmetic_result.status == IntegerStatus::NotInteger);

    stored = db.get(name);
    assert(stored.has_value());
    assert(*stored == "10.5");

    const std::string min_value =
        std::to_string(std::numeric_limits<std::int64_t>::min());

    const std::string max_value =
        std::to_string(std::numeric_limits<std::int64_t>::max());

    db.set(name, min_value);

    arithmetic_result = db.increment(name);

    assert(arithmetic_result.status == IntegerStatus::Success);
    assert(arithmetic_result.value ==
           std::numeric_limits<std::int64_t>::min() + 1);

    stored = db.get(name);
    assert(stored.has_value());
    assert(*stored == std::to_string(
        std::numeric_limits<std::int64_t>::min() + 1
    ));

    db.set(name, max_value);

    arithmetic_result = db.increment(name);

    assert(arithmetic_result.status == IntegerStatus::OutOfRange);

    stored = db.get(name);
    assert(stored.has_value());
    assert(*stored == max_value);

    // DECR tests

    value = "10";
    db.set(name, value);

    arithmetic_result = db.decrement(name);

    assert(arithmetic_result.status == IntegerStatus::Success);
    assert(arithmetic_result.value == 9);

    stored = db.get(name);
    assert(stored.has_value());
    assert(*stored == "9");

    value = "-5";
    db.set(name, value);

    arithmetic_result = db.decrement(name);

    assert(arithmetic_result.status == IntegerStatus::Success);
    assert(arithmetic_result.value == -6);

    stored = db.get(name);
    assert(stored.has_value());
    assert(*stored == "-6");

    value = "hello";
    db.set(name, value);

    arithmetic_result = db.decrement(name);

    assert(arithmetic_result.status == IntegerStatus::NotInteger);

    stored = db.get(name);
    assert(stored.has_value());
    assert(*stored == "hello");

    value = "10.5";
    db.set(name, value);

    arithmetic_result = db.decrement(name);

    assert(arithmetic_result.status == IntegerStatus::NotInteger);

    stored = db.get(name);
    assert(stored.has_value());
    assert(*stored == "10.5");

    db.set(name, min_value);

    arithmetic_result = db.decrement(name);

    assert(arithmetic_result.status == IntegerStatus::OutOfRange);

    stored = db.get(name);
    assert(stored.has_value());
    assert(*stored == min_value);

    db.set(name, max_value);

    arithmetic_result = db.decrement(name);

    assert(arithmetic_result.status == IntegerStatus::Success);
    assert(arithmetic_result.value ==
           std::numeric_limits<std::int64_t>::max() - 1);

    stored = db.get(name);
    assert(stored.has_value());
    assert(*stored == std::to_string(
        std::numeric_limits<std::int64_t>::max() - 1
    ));

    // EXISTS tests

    db.set("username", "Akash");

    assert(db.exists("username"));
    assert(!db.exists("nonexistent"));
    assert(db.exists("empty"));

    // TYPE tests

    assert(db.type("username") == ValueType::String);
    assert(db.type("empty") == ValueType::String);

    db.set("number", "123");

    assert(db.type("number") == ValueType::String);
    assert(db.type("nonexistent") == ValueType::None);

        // MSET tests

    db.set_many({
        {"mset_name", "Akash"},
        {"mset_age", "17"},
        {"mset_country", "India"}
    });

    auto mset_name = db.get("mset_name");
    auto mset_age = db.get("mset_age");
    auto mset_country = db.get("mset_country");

    assert(mset_name.has_value());
    assert(*mset_name == "Akash");

    assert(mset_age.has_value());
    assert(*mset_age == "17");

    assert(mset_country.has_value());
    assert(*mset_country == "India");

    // MSET overwrites existing values

    db.set_many({
        {"mset_name", "Banana"}
    });

    auto overwritten = db.get("mset_name");

    assert(overwritten.has_value());
    assert(*overwritten == "Banana");

    // MSET handles empty values

    db.set_many({
        {"mset_empty", ""}
    });

    auto mset_empty = db.get("mset_empty");

    assert(mset_empty.has_value());
    assert(mset_empty->empty());

    // MSET duplicate keys: last value wins

    db.set_many({
        {"duplicate", "first"},
        {"duplicate", "second"},
        {"duplicate", "third"}
    });

    auto duplicate = db.get("duplicate");

    assert(duplicate.has_value());
    assert(*duplicate == "third");

    // MGET tests

    // Retrieve one key

    auto single_result = db.get_many({"mset_name"});

    assert(single_result.size() == 1);
    assert(single_result[0].has_value());
    assert(*single_result[0] == "Banana");

    // Retrieve multiple keys

    auto multiple_result = db.get_many({
        "mset_name",
        "mset_age",
        "mset_country"
    });

    assert(multiple_result.size() == 3);

    assert(*multiple_result[0] == "Banana");
    assert(*multiple_result[1] == "17");
    assert(*multiple_result[2] == "India");

    // Retrieve missing keys

    auto missing_result = db.get_many({
        "mset_name",
        "nonexistent_key"
    });

    assert(missing_result.size() == 2);
    assert(missing_result[0].has_value());
    assert(!missing_result[1].has_value());

    // Preserve requested order

    auto ordered_result = db.get_many({
        "mset_country",
        "mset_name",
        "mset_age"
    });

    assert(*ordered_result[0] == "India");
    assert(*ordered_result[1] == "Banana");
    assert(*ordered_result[2] == "17");

    // Handle duplicate keys

    auto duplicate_result = db.get_many({
        "mset_name",
        "mset_name"
    });

    assert(duplicate_result.size() == 2);
    assert(*duplicate_result[0] == "Banana");
    assert(*duplicate_result[1] == "Banana");

    // Handle empty strings

    auto empty_result = db.get_many({"mset_empty"});

    assert(empty_result.size() == 1);
    assert(empty_result[0].has_value());
    assert(empty_result[0]->empty());

    // Empty input

    auto no_results = db.get_many({});

    assert(no_results.empty());

    // MGET must not create missing keys

    assert(!db.exists("nonexistent_key"));

    db.set("john", "100");
    assert(db.expire("john", 10));
    assert(db.expire("jack", 30) == false);
    db.set("jay", "100");
    assert(db.expire("jay", 0));
    db.set("joe", "100");
    assert(db.expire("joe", -5));
    assert(db.expire("joe", 5) == false);

    
    Database persist_db;

    // Existing key with active expiration
    persist_db.set("persist1", "hello");
    assert(persist_db.expire("persist1", 60));

    assert(persist_db.persist("persist1"));
    assert(persist_db.ttl("persist1") == -1);

    // Verify the value was preserved
    auto value1 = persist_db.get("persist1");
    assert(value1.has_value());
    assert(*value1 == "hello");

    // Existing key without expiration
    assert(!persist_db.persist("persist1"));

    // Missing key
    assert(!persist_db.persist("does_not_exist"));

    // Already-expired key
    persist_db.set("persist_expired", "temporary");
    assert(persist_db.expire("persist_expired", 1));

    std::this_thread::sleep_for(std::chrono::milliseconds(1100));

    assert(!persist_db.persist("persist_expired"));

    // Verify the expired key was deleted
    assert(persist_db.get("persist_expired") == std::nullopt);
    assert(persist_db.ttl("persist_expired") == -2);

    Database get_expiration_db;

    // Normal key
    get_expiration_db.set("normal", "hello");
    assert(get_expiration_db.get("normal") == "hello");

    // Key with active expiration
    get_expiration_db.set("temporary", "value");
    assert(get_expiration_db.expire("temporary", 60));
    assert(get_expiration_db.get("temporary") == "value");

    // Key that expires
    get_expiration_db.set("expiring", "temporary");
    assert(get_expiration_db.expire("expiring", 1));

    std::this_thread::sleep_for(std::chrono::milliseconds(1100));

    assert(!get_expiration_db.get("expiring").has_value());

    // Key must actually be deleted
    assert(get_expiration_db.ttl("expiring") == -2);


    Database erase_db;

    // Delete an ordinary key
    erase_db.set("normal", "hello");
    assert(erase_db.erase("normal") == 1);
    assert(!erase_db.exists("normal"));

    // Delete a missing key
    assert(erase_db.erase("missing") == 0);

    // Delete a key with active expiration
    erase_db.set("temporary", "value");
    assert(erase_db.expire("temporary", 60));
    assert(erase_db.erase("temporary") == 1);
    assert(erase_db.ttl("temporary") == -2);

    // Delete an already-expired key
    erase_db.set("expiring", "value");
    assert(erase_db.expire("expiring", 1));

    std::this_thread::sleep_for(std::chrono::milliseconds(1100));

    assert(erase_db.erase("expiring") == 0);
    assert(erase_db.ttl("expiring") == -2);

    Database counter_db;
    counter_db.set("incr_expired", "50");
    assert(counter_db.expire("incr_expired", 1));

    std::this_thread::sleep_for(std::chrono::milliseconds(1100));
    auto incr_result = counter_db.increment("incr_expired");

    assert(incr_result.status == IntegerStatus::Success);
    assert(incr_result.value == 1);

    auto incr_value = counter_db.get("incr_expired");
    assert(incr_value.has_value());
    assert(*incr_value == "1");

    counter_db.set("decr_expired", "50");
    assert(counter_db.expire("decr_expired", 1));

    std::this_thread::sleep_for(std::chrono::milliseconds(1100));

    auto decr_result = counter_db.decrement("decr_expired");

    assert(decr_result.status == IntegerStatus::Success);
    assert(decr_result.value == -1);


    auto decr_value = counter_db.get("decr_expired");
    assert(decr_value.has_value());
    assert(*decr_value == "-1");

    Database overwrite_db;

    // SET removes previous expiration
    overwrite_db.set("set_ttl", "old");
    assert(overwrite_db.expire("set_ttl", 60));

    overwrite_db.set("set_ttl", "new");

    assert(overwrite_db.ttl("set_ttl") == -1);
    assert(overwrite_db.get("set_ttl") == "new");

    // MSET removes previous expiration
    overwrite_db.set("mset_ttl", "old");
    assert(overwrite_db.expire("mset_ttl", 60));

    overwrite_db.set_many({{"mset_ttl", "new"}});

    assert(overwrite_db.ttl("mset_ttl") == -1);
    assert(overwrite_db.get("mset_ttl") == "new");
    
    {
    Database snapshot_db;

    // Permanent key
    snapshot_db.set("name", "Akash");

    // Key with active expiration
    snapshot_db.set("city", "Bengaluru");
    assert(snapshot_db.expire("city", 60));

    // Key that will expire
    snapshot_db.set("temporary", "value");
    assert(snapshot_db.expire("temporary", 1));

    std::this_thread::sleep_for(std::chrono::milliseconds(1100));

    auto entries = snapshot_db.snapshot_entries();

    assert(entries.size() == 2);

    bool found_name = false;
    bool found_city = false;
    bool found_temporary = false;

    for (const auto& entry : entries) {
        if (entry.key == "name") {
            found_name = true;
            assert(entry.value == "Akash");
            assert(!entry.expires_at_unix_ms.has_value());
        }

        if (entry.key == "city") {
            found_city = true;
            assert(entry.value == "Bengaluru");
            assert(entry.expires_at_unix_ms.has_value());

            auto now_ms =
                std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::system_clock::now().time_since_epoch()
                ).count();

            assert(*entry.expires_at_unix_ms > static_cast<std::uint64_t>(now_ms));
        }

        if (entry.key == "temporary") {
            found_temporary = true;
        }
    }

    assert(found_name);
    assert(found_city);
    assert(!found_temporary);

    // Verify expired key was actually removed
    assert(snapshot_db.ttl("temporary") == -2);
}

    std::cout << "All database tests passed!\n";

    return 0;
}
