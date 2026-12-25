#include "persistence.hpp"
#include "database.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <istream>
#include <ostream>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

bool write_u32(std::ostream& out, std::uint32_t value) {
    unsigned char bytes[4];

    for (unsigned int i = 0; i < 4; i++) {
        bytes[i] = static_cast<unsigned char>(
            (value >> (i * 8)) & 0xFF
        );
    }

    out.write(
        reinterpret_cast<const char*>(bytes),
        sizeof(bytes)
    );

    return out.good();
}

bool write_u64(std::ostream& out, std::uint64_t value) {
    unsigned char bytes[8];

    for (unsigned int i = 0; i < 8; i++) {
        bytes[i] = static_cast<unsigned char>(
            (value >> (i * 8)) & 0xFF
        );
    }

    out.write(
        reinterpret_cast<const char*>(bytes),
        sizeof(bytes)
    );

    return out.good();
}

bool read_u32(std::istream& in, std::uint32_t& value) {
    unsigned char bytes[4];

    in.read(
        reinterpret_cast<char*>(bytes),
        sizeof(bytes)
    );

    if (!in) {
        return false;
    }

    std::uint32_t result = 0;

    for (unsigned int i = 0; i < 4; i++) {
        result |= static_cast<std::uint32_t>(bytes[i]) << (i * 8);
    }

    value = result;
    return true;
}

bool read_u64(std::istream& in, std::uint64_t& value) {
    unsigned char bytes[8];

    in.read(
        reinterpret_cast<char*>(bytes),
        sizeof(bytes)
    );

    if (!in) {
        return false;
    }

    std::uint64_t result = 0;

    for (unsigned int i = 0; i < 8; i++) {
        result |= static_cast<std::uint64_t>(bytes[i]) << (i * 8);
    }

    value = result;
    return true;
}

bool write_string(std::ostream& out, const std::string& value) {
    constexpr std::size_t MAX_STRING_SIZE = 64 * 1024 * 1024;

    if (value.size() > MAX_STRING_SIZE){
        std::cerr << "Value String too big\n";
        return false;
    }
    
    std::uint32_t len = static_cast<std::uint32_t>(value.size());
    
    if (!write_u32(out, len)) {
        std::cerr << "String too big\n";
        return false;
    } else {
        out.write(value.data(), static_cast<std::streamsize>(value.size()));
        return out.good();
    }
}

bool read_string(std::istream& in, std::string& value) {
    std::uint32_t len = 0;
    constexpr std::size_t MAX_STRING_SIZE = 64 * 1024 * 1024;

    if (!read_u32(in, len)) {
        return false;
    }

    if (len > MAX_STRING_SIZE) {
        return false;
    }

    std::string temp(len, '\0');

    if (len > 0) {
        in.read(temp.data(), static_cast<std::streamsize>(len));

        if (in.gcount() != static_cast<std::streamsize>(len)) {
            return false;
        }
    }

    value = std::move(temp);
    return true;
}

bool save_snapshot(Database& database, const std::string& filename) {
    auto entries = database.snapshot_entries();

    std::filesystem::path temp_path = filename + ".tmp";

    std::ofstream outFile(temp_path,std::ios::binary | std::ios::trunc);

    if (!outFile.is_open()) {
        std::cerr << "Failed to open snapshot file\n";
        return false;
    }

    auto cleanup = [&]() {
        outFile.close();

        std::error_code ec;
        std::filesystem::remove(temp_path, ec);

        return false;
    };

    const std::string magic = "MYRDB001";

    outFile.write(magic.data(), magic.size());

    if (!outFile.good() || !write_u64(outFile, static_cast<std::uint64_t>(entries.size()))) {
        return cleanup();
    }

    for (const auto& entry : entries) {
        if (!write_string(outFile, entry.key) || !write_string(outFile, entry.value)) {
            return cleanup();
        }

        char expiration_flag = entry.expires_at_unix_ms.has_value() ? 1 : 0;

        outFile.put(expiration_flag);

        if (!outFile.good()) {
            return cleanup();
        }

        if (entry.expires_at_unix_ms.has_value()) {
            if (!write_u64(outFile, *entry.expires_at_unix_ms)) {
                return cleanup();
            }
        }
    }

    outFile.flush();

    if (!outFile.good()) {
        return cleanup();
    }

    outFile.close();

    if (outFile.fail()) {
        std::error_code ec;
        std::filesystem::remove(temp_path, ec);
        return false;
    }

    std::error_code ec;

    std::filesystem::rename(temp_path, filename, ec);

    if (ec) {
        std::cerr << "Failed to replace snapshot: "
                  << ec.message() << '\n';

        std::filesystem::remove(temp_path, ec);
        return false;
    }

    return true;
}

bool load_snapshot(Database& database, const std::string& filename) {
    std::ifstream file(filename, std::ios::binary);

    if (!file.is_open()) {
        std::cerr << "Failed to open file" << std::endl;
        return false;   
    }

    char magic[8];

    file.read(magic, sizeof(magic));

    if (file.gcount() != sizeof(magic)) {
        return false;
    }

    if (std::string(magic, sizeof(magic)) != "MYRDB001") {
        return false;
    }

    std::uint64_t entry_count = 0;

    if (!read_u64(file, entry_count)) {
        return false;
    }

    constexpr std::uint64_t MAX_ENTRIES = 1'000'000;
    if (entry_count > MAX_ENTRIES) {
        return false;
    }

    std::vector<SnapshotEntry> entries;
    entries.reserve(static_cast<std::size_t>(entry_count));

    for (std::uint64_t i = 0; i < entry_count; ++i) {
        SnapshotEntry entry;

        if (!read_string(file, entry.key)) {
            return false;
        }

        if (!read_string(file, entry.value)) {
            return false;
        }
        char expiration_flag;

        if (!file.get(expiration_flag)) {
            return false;
        }
        
        if (expiration_flag == 0) {
            entry.expires_at_unix_ms = std::nullopt;
        } else if (expiration_flag == 1) {
            std::uint64_t expiration_timestamp = 0;

            if (!read_u64(file, expiration_timestamp)) {
                return false;
            }

            entry.expires_at_unix_ms = expiration_timestamp;
        } 
        else {
            return false;
        }
        
        entries.push_back(std::move(entry));
    }

    if (file.peek() != std::char_traits<char>::eof()) {
        return false;
    }
    if (file.bad()) {
        return false;
    }

    return database.restore(entries);
}