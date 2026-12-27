#include "database.hpp"

#include <cassert>
#include <chrono>
#include <string>
#include <thread>
#include <iostream>

void wait_for_expiration() {
    std::this_thread::sleep_for(std::chrono::milliseconds(1100));
}

void test_zero_checks() {
    Database db;
    
    db.set("key", "value");
    db.expire("key", 1);
    wait_for_expiration();

    assert(db.active_expire(0) == 0);
    assert(db.active_expire(1) == 1);
    assert(!db.get("key").has_value());
}

void test_no_expiring_keys() {
    Database db;
    db.set("permanent", "value");

    assert(db.active_expire(10) == 0);
    assert(db.get("permanent").has_value());
}

void test_expired_key()
{
    Database db;

    db.set("key", "value");
    db.expire("key", 1);

    wait_for_expiration();

    assert(db.active_expire(10) == 1);
    assert(!db.get("key").has_value());
}

void test_unexpired_key()
{
    Database db;

    db.set("key", "value");
    db.expire("key", 60);

    assert(db.active_expire(10) == 0);

    auto value = db.get("key");
    assert(value.has_value());
    assert(*value == "value");
}

void test_max_checks() {
    Database db;
    
    for (int i = 0; i < 3; i++) {
        std::string key = "key" + std::to_string(i);
    
        db.set(key, "value");
        db.expire(key, 1);
    }
    wait_for_expiration();

    assert(db.active_expire(2) == 2);
    assert(db.active_expire(2) == 1);
    assert(db.active_expire(2) == 0);
}

void test_cursor_rotation() {
    Database db;

    for (int i = 0; i < 100; i++) {
        std::string key = "long" + std::to_string(i);

        db.set(key, "value");
        db.expire(key, 60);
    }

    for (int i = 0; i < 5; i++) {
        std::string key = "short" + std::to_string(i);
        db.set(key, "value");
        db.expire(key, 1);
    }

    wait_for_expiration();

    std::size_t removed = 0;

    for (int i = 0; i < 110 && removed < 5; i++) {
        removed += db.active_expire(1);
    }

    assert(removed == 5);

    for (int i = 0; i < 100; i++) {
        std::string key = "long" + std::to_string(i);
        assert(db.get(key).has_value());
    }

    for (int i = 0; i < 5; i++) {
        std::string key = "short" + std::to_string(i);
        assert(!db.get(key).has_value());
    }
}

int main() {
    test_zero_checks();
    test_no_expiring_keys();
    test_expired_key();
    test_unexpired_key();
    test_max_checks();
    test_cursor_rotation();

    std::cout << "All active expiration tests passed!\n";
    return 0;
}