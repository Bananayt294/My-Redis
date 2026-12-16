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

    std::cout << "All database tests passed!\n";
}