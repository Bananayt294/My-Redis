#pragma once

#include <cstdint>
#include <iosfwd>
#include <string>

class Database;

bool save_snapshot(
    Database& database,
    const std::string& filename
);

inline constexpr char DEFAULT_SNAPSHOT_FILENAME[] = "myredis.rdb";

bool write_u32(std::ostream& out, std::uint32_t value);
bool write_u64(std::ostream& out, std::uint64_t value);
bool read_u32(std::istream& in, std::uint32_t& value);
bool read_u64(std::istream& in, std::uint64_t& value);
bool write_string(std::ostream& out, const std::string& value);
bool read_string(std::istream& in, std::string& value);
bool load_snapshot(Database& database, const std::string& filename);