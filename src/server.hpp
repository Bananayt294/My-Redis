#pragma once

#include "database.hpp"
#include <signal.h>
#include <cstdint>
#include <cstddef>
#include <string>
#include <unordered_map>

enum class ReadStatus {
    Data,
    WouldBlock,
    Closed,
    Error
};

enum class WriteStatus {
    Drained,
    WouldBlock,
    Error
};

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
    int signal_fd_ = -1;
    bool running_ = false;
    int timer_fd_ = -1;

    sigset_t old_signal_mask_{};
    bool signal_mask_saved_ = false;

    std::unordered_map<int, ClientState> clients_;
    Database database_;

    static constexpr std::size_t MAX_CLIENT_INPUT_BUFFER = 4 * 1024 * 1024;
    static constexpr std::size_t MAX_CLIENT_OUTPUT_BUFFER = 4 * 1024 * 1024;
    static constexpr std::size_t HIGH_WATERMARK = 3 * 1024 * 1024;
    static constexpr std::size_t LOW_WATERMARK = 1 * 1024 * 1024;

    bool update_client_events(int epoll_fd, int client_fd, const ClientState& client);
    bool has_pending_output(const ClientState& client);
    std::size_t pending_output_size(const ClientState& client);
    WriteStatus flush_output(int fd, ClientState& client);
    bool process_input_buffer(ClientState& client, int fd);
    ReadStatus try_read(int fd, char* buffer, std::size_t capacity, std::size_t& bytes_read);
    bool set_nonblocking(int fd);
    void update_read_pause_state(ClientState& client);
    void cleanup();
};