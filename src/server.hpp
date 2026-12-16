#pragma once

#include "database.hpp"

#include <cstdint>
#include <cstddef>
#include <string>
#include <unordered_map>

class Server {
public:
    explicit Server(std::uint16_t port = 1234);
    ~Server();

    Server(const Server&) = delete;
    Server& operator=(const Server&) = delete;

    bool start();
    void run();

private:
    struct ClientState {
        std::string input_buffer;
        std::string output_buffer;
        std::size_t output_offset = 0;
        bool readPaused = false;
    };

    std::uint16_t port_;

    int server_fd_ = -1;
    int epoll_fd_ = -1;

    std::unordered_map<int, ClientState> clients_;
    Database database_;
};