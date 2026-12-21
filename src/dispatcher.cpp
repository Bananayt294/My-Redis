#include "dispatcher.hpp"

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
    else if (command == "INCR") {
        if (args.size() != 2) {
            response = "-ERR wrong number of arguments for 'incr' command\r\n";
        }
        else {
            IntegerResult result = database.increment(args[1]);

            switch (result.status) {
                case IntegerStatus::Success:
                    response = ":";
                    response += std::to_string(result.value);
                    response += "\r\n";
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
                    response = ":";
                    response += std::to_string(result.value);
                    response += "\r\n";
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
    else if (command == "EXISTS") {
        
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

            response = ":";
            response += std::to_string(deleted);
            response += "\r\n";
        }
    }
    else {
        response = "-ERR unknown command\r\n";
    }
}