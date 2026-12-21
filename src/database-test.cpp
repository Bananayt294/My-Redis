#include "database.hpp"
#include <iostream>
#include <cassert>
#include <string>

int main() {
    Database db;

    std::string name = "Name";
    std::string value = "Akash";

    // Test 1: Store a key
    db.set(name, value);

    // Test 2: Retrieve an existing key
    auto result = db.get(name);

    assert(result.has_value());
    assert(*result == "Akash");

    // Test 3: Retrieve a nonexistent key
    auto missing = db.get("NA");

    assert(!missing.has_value());

    // Test 4: Overwrite an existing key
    value = "John";
    db.set(name, value);

    auto updated = db.get(name);

    assert(updated.has_value());
    assert(*updated == "John");

    // Test 5: Delete an existing key
    assert(db.erase(name) == 1);

    // Verify deletion
    assert(!db.get(name).has_value());

    // Test 6: Delete a nonexistent key
    assert(db.erase(name) == 0);

    // Test 7: Store an empty string
    db.set("empty", "");

    auto empty = db.get("empty");

    assert(empty.has_value());
    assert(empty->empty());

    value = "10"
    db.set(name, value);
    auto result = db.increment(name);
    assert(result.status == IntegerStatus::Success);
    assert(result.value == 11);
    
    auto stored = db.get(name);
    assert(stored.has_value());
    assert(*stored == 11);

    
    value = "-5"
    db.set(name, value);
    auto result = db.increment(name);
    assert(result.status == IntegerStatus::Success);
    assert(result.value == -4);
    
    auto stored = db.get(name);
    assert(stored.has_value());
    assert(*stored == -4);
    
    value = "hello";
    db.set(name, value);
    auto result = db.increment(name);
    assert(result.status == IntegerStatus::NotInteger);
    
    auto stored = db.get(name);
    assert(stored.has_value());
    assert(*stored == "hello");
    
    
    value = "10.5";
    db.set(name, value);
    auto result = db.increment(name);
    assert(result.status == IntegerStatus::NotInteger);
    
    auto stored = db.get(name);
    assert(stored.has_value());
    assert(*stored == "10.5");
    
    db.set(name, std::to_string(std::numeric_limits<std::int64_t>::min()));
    auto result = db.increment(name);
    assert(result.status = IntegerResult::Success);

    
    db.set(name, std::to_string(std::numeric_limits<std::int64_t>::max()));
    auto result = db.increment(name);
    assert(result.status = IntegerResult::OutOfRange);

    value = "10"
    db.set(name, value);
    auto result = db.decrement(name);
    assert(result.status == IntegerStatus::Success);
    assert(result.value == 9);
    
    auto stored = db.get(name);
    assert(stored.has_value());
    assert(*stored == 9);


    
    value = "-5"
    db.set(name, value);
    auto result = db.decrement(name);
    assert(result.status == IntegerStatus::Success);
    assert(result.value == -6);
    
    auto stored = db.get(name);
    assert(stored.has_value());
    assert(*stored == -6);
    
    value = "hello";
    db.set(name, value);
    auto result = db.decrement(name);
    assert(result.status == IntegerStatus::NotInteger);
    
    auto stored = db.get(name);
    assert(stored.has_value());
    assert(*stored == "hello");
    
    
    value = "10.5";
    db.set(name, value);
    auto result = db.decrement(name);
    assert(result.status == IntegerStatus::NotInteger);
    
    auto stored = db.get(name);
    assert(stored.has_value());
    assert(*stored == "10.5");

    db.set(name, std::to_string(std::numeric_limits<std::int64_t>::min()));
    auto result = db.decrement(name);
    assert(result.status = IntegerStatus::OutOfRange);

    
    db.set(name, std::to_string(std::numeric_limits<std::int64_t>::max()));
    auto result = db.increment(name);
    assert(result.status = IntegerStatus::Success);

    std::cout << "All database tests passed!\n";
}