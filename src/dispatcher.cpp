
#include "dispatcher.hpp"

#include "persistence.hpp"
#include <algorithm>
#include <cctype>

void dispatch_command(
    const std::vector<std::string>& args,
    Database& database,
    std::string& response
) {
    response.clear();

    if (args.empty()) {
        response = "-ERR empty command\r\n";
        return;
    }

    std::string command = args[0];

    std::transform(
        command.begin(),
        command.end(),
        command.begin(),
        [](unsigned char c) {
            return static_cast<char>(std::toupper(c));
        }
    );

    if (command == "SET") {
        if (args.size() != 3) {
            response = "-ERR wrong number of arguments for 'set' command\r\n";
            return;
        }

        database.set(args[1], args[2]);
        response = "+OK\r\n";
    }
    else if (command == "PING") {
        if (args.size() == 1) {
            response = "+PONG\r\n";
        }
        else if (args.size() == 2) {
            response = "$";
            response += std::to_string(args[1].size());
            response += "\r\n";
            response += args[1];
            response += "\r\n";
        }
        else {
            response = "-ERR wrong number of arguments for 'ping' command\r\n";
        }
    }
    else if (command == "ECHO") {
        if (args.size() != 2) {
            response = "-ERR wrong number of arguments for 'echo' command\r\n";
        }
        else {
            const std::string& message = args[1];

            response = "$";
            response += std::to_string(message.size());
            response += "\r\n";
            response += message;
            response += "\r\n";
        }
    }
    else if (command == "GET") {
        if (args.size() != 2) {
            response = "-ERR wrong number of arguments for 'get' command\r\n";
        }
        else {
            auto value = database.get(args[1]);

            if (!value.has_value()) {
                response = "$-1\r\n";
            }
            else {
                const std::string& stored_value = *value;

                response = "$";
                response += std::to_string(stored_value.size());
                response += "\r\n";
                response += stored_value;
                response += "\r\n";
            }
        }
    }
    else if (command == "MGET") {
        if (args.size() < 2) {
            response = "-ERR wrong number of arguments for 'mget' command\r\n";
        }
        else{
            std::vector<std::string> keys;
            keys.reserve(args.size() - 1);

            for (std::size_t i = 1; i < args.size(); i++) {
                keys.push_back(args[i]);
            }

            auto values = database.get_many(keys);
            response += "*";
            response += std::to_string(values.size());
            response += "\r\n";

            for (const auto& value : values) {
                if (!value.has_value()) {
                    response += "$-1\r\n";
                }
                else{
                    response += "$";
                    response += std::to_string(value -> size());
                    response += "\r\n";
                    response += *value;
                    response += "\r\n";
                }
            }
       }
    }
    else if (command == "MSET") {
        if (args.size() < 3 || (args.size() - 1) % 2 != 0) {
            response = "-ERR wrong number of arguments for 'mset' command\r\n";
        }
        else {
            std::vector<std::pair<std::string, std::string>> entries;
            entries.reserve((args.size() - 1) / 2);

            for (std::size_t i = 1; i < args.size(); i+=2) {
                entries.emplace_back(args[i], args[i + 1]);
            }

            database.set_many(entries);
            response += "+OK\r\n";
        }
    }
    else if (command == "INCR") {
        if (args.size() != 2) {
            response = "-ERR wrong number of arguments for 'incr' command\r\n";
        }
        else {
            IntegerResult result = database.increment(args[1]);

            switch (result.status) {
                case IntegerStatus::Success:
                    response = ":" + std::to_string(result.value) + "\r\n";
                    break;

                case IntegerStatus::NotInteger:
                    response = "-ERR value is not an integer or out of range\r\n";
                    break;

                case IntegerStatus::OutOfRange:
                    response = "-ERR increment or decrement would overflow\r\n";
                    break;
            }
        }
    }
    else if (command == "DECR") {
        if (args.size() != 2) {
            response = "-ERR wrong number of arguments for 'decr' command\r\n";
        }
        else {
            IntegerResult result = database.decrement(args[1]);

            switch (result.status) {
                case IntegerStatus::Success:
                    response = ":" + std::to_string(result.value) + "\r\n";
                    break;

                case IntegerStatus::NotInteger:
                    response = "-ERR value is not an integer or out of range\r\n";
                    break;

                case IntegerStatus::OutOfRange:
                    response = "-ERR increment or decrement would overflow\r\n";
                    break;
            }
        }
    }
    else if (command == "DEL") {
        if (args.size() < 2) {
            response = "-ERR wrong number of arguments for 'del' command\r\n";
        }
        else {
            std::size_t deleted = 0;

            for (std::size_t i = 1; i < args.size(); i++) {
                deleted += database.erase(args[i]);
            }

            response = ":" + std::to_string(deleted) + "\r\n";
        }
    }
    else if (command == "EXISTS") {
        if (args.size() < 2) {
            response = "-ERR wrong number of arguments for 'exists' command\r\n";
        }
        else {
            std::size_t count = 0;

            for (std::size_t i = 1; i < args.size(); i++) {
                if (database.exists(args[i])) {
                    count++;
                }
            }

            response = ":" + std::to_string(count) + "\r\n";
        }
    }
    else if (command == "TYPE") {
        if (args.size() != 2) {
            response = "-ERR wrong number of arguments for 'type' command\r\n";
        }
        else {
            ValueType value_type = database.type(args[1]);

            switch (value_type) {
                case ValueType::String:
                    response = "+string\r\n";
                    break;

                case ValueType::None:
                    response = "+none\r\n";
                    break;
            }
        }
    }
    else if (command == "EXPIRE") {
        if (args.size() != 3) {
            response = "-ERR wrong number of arguments for 'expire' command\r\n";
        }
        else {
            std::int64_t seconds = 0;
            
            auto [ptr, ec] = std::from_chars(
                                args[2].data(), 
                                args[2].data() + args[2].size(), 
                                seconds
                            );

            if (ec != std::errc{} || ptr != args[2].data() + args[2].size()) {
                response = "-ERR value is not an integer or out of range\r\n";
            }
            else {
                std::string key = args[1];

                if (key.empty()) {
                    response = ":0\r\n";
                }
                
                if (database.expire(key, seconds)) {
                    response = ":1\r\n";
                } else{
                    response = ":0\r\n";
                }                 
            }
        }
    }
    else if (command == "TTL") {
        if (args.size() != 2) {
            response = "-ERR wrong number of arguments for 'ttl' command\r\n";
        }
        else{
            response = ":" + std::to_string(database.ttl(args[1])) + "\r\n";
        }
    }
    else if (command == "PERSIST") {
        if (args.size() != 2) {
            response = "-ERR wrong number of arguments for 'persist' command\r\n";
        }
        else{
            if (database.persist(args[1])){
                response = ":1\r\n";
            }
            else {
                response = ":0\r\n";
            }
        }
    }
    else if (command == "SAVE") {
        if (args.size() != 1) {
            response = "-ERR wrong number of arguments for 'SAVE' command\r\n";
        }

        if (!save_snapshot(database, DEFAULT_SNAPSHOT_FILENAME)) {
            response = "-ERR failed to save snapshot\r\n";
        }

        response = "+OK\r\n";
    }
    else {
        response = "-ERR unknown command\r\n";
    }
}
