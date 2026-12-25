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

bool load_snapshot(Database& datbase, const std::string& filename) {

}