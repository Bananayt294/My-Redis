#include <iostream>
#include <string>
#include <cstdint>
#include <cstddef>
#include <cerrno>
#include <cstdlib>
#include <cstdio>

#include <sys/socket.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/epoll.h>
#include <unordered_map>
#include <cstring>
#include "resp.hpp"
#include <vector>
#include <algorithm>
#include <cctype>

constexpr std::size_t MAX_CLIENT_INPUT_BUFFER = 4 * 1024 * 1024;
constexpr std::size_t MAX_CLIENT_OUTPUT_BUFFER = 4 * 1024 * 1024;
constexpr std::size_t HIGH_WATERMARK = 3 * 1024 * 1024;
constexpr std::size_t LOW_WATERMARK = 1 * 1024 * 1024;

enum class ReadStatus {
    Data,
    WouldBlock,
    Closed,
    Error
};

struct ClientState{
    std::string input_buffer;
    std::string output_buffer;
    std::size_t output_offset = 0;
    bool readPaused = false;
};

enum class WriteStatus{
    Drained,
    WouldBlock,
    Error
};

struct ServerState {
    std::unordered_map<std::string, std::string> database;
};

constexpr std::size_t kMaxMessage = 4096;

[[noreturn]] void die(const char* message)
{
    perror(message);
    std::exit(EXIT_FAILURE);
}

bool set_nonblocking(int fd) {
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags == -1) {
        std::cerr << "Error Retrieving flags" << std::endl;
        return false;
    }
    int err = fcntl(fd, F_SETFL, flags | O_NONBLOCK);
    if (err == -1) {
        std::cerr << "Error Setting Flags" << std::endl;
        return false;
    }
    return true;
}

std::size_t pending_output_size(const ClientState& client){
    return client.output_buffer.size() - client.output_offset;
}

void update_read_pause_state(ClientState& client) {
    std::size_t pending = pending_output_size(client);
    if (!client.readPaused && pending >= HIGH_WATERMARK) {
        client.readPaused = true;
    }
    else if (client.readPaused && pending <= LOW_WATERMARK) {
        client.readPaused = false;
    }
}


ReadStatus try_read(int fd, char* buffer, std::size_t capacity, std::size_t& bytes_read) {
    bytes_read = 0;
    while (true) {
        ssize_t rv = recv(fd, buffer, capacity, 0);
        if (rv > 0) {
            bytes_read = static_cast<std::size_t>(rv);
            return ReadStatus::Data;
        }
        if (rv == 0) {
            return ReadStatus::Closed;
        }
        if (errno == EINTR) {
            continue;
        }
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            return ReadStatus::WouldBlock;
        }
        return ReadStatus::Error;
    }
}

bool process_input_buffer(ClientState& client, int fd, ServerState& server) {
    while (!client.input_buffer.empty()) {

        std::vector<std::string> args;
        std::size_t consumed = 0;

        ParseStatus status = parse_command(
            client.input_buffer,
            args,
            consumed
        );

        if (status == ParseStatus::Incomplete) {
            return true;
        }

        if (status == ParseStatus::Error) {
            std::cerr << "Invalid RESP request from client " << fd << '\n';
            return false;
        }

        if (consumed == 0 || consumed > client.input_buffer.size()) {
            return false;
        }

        if (args.empty()) {
            client.output_buffer += "-ERR empty command\r\n";
        }
        else {
            std::string command = args[0];

            std::transform(
                command.begin(),
                command.end(),
                command.begin(),
                [](unsigned char c) {
                    return static_cast<char>(std::toupper(c));
                }
            );

            std::cout << "Client " << fd
                      << " sent command: " << command << '\n';

            if (command == "PING") {
                if (args.size() == 1) {
                    client.output_buffer += "+PONG\r\n";
                }
                else if (args.size() == 2) {
                    const std::string& message = args[1];

                    client.output_buffer += "$";
                    client.output_buffer += std::to_string(message.size());
                    client.output_buffer += "\r\n";
                    client.output_buffer += message;
                    client.output_buffer += "\r\n";
                }
                else {
                    client.output_buffer += "-ERR wrong number of arguments for 'ping' command\r\n";
                }
            }
            else if (command == "ECHO") {
                if (args.size() != 2) {
                    client.output_buffer += "-ERR wrong number of arguments for 'echo' command\r\n";
                }
                else {
                    const std::string& message = args[1];

                    client.output_buffer += "$";
                    client.output_buffer += std::to_string(message.size());
                    client.output_buffer += "\r\n";
                    client.output_buffer += message;
                    client.output_buffer += "\r\n";
                }
            }
            else if (command == "SET") {
                if (args.size() != 3) {
                    client.output_buffer += "-ERR wrong number of arguments for 'set' command\r\n"; 
                }
                else {
                    server.database[args[1]] = args[2];
                    client.output_buffer += "+OK\r\n";
                }
            }
            else if (command == "GET") {
                if (args.size() != 2) {
                    client.output_buffer += "-ERR wrong number of arguments for 'get' command\r\n";
                }
                else {
                    auto it = server.database.find(args[1]);

                    if (it == server.database.end()) {
                        client.output_buffer += "$-1\r\n";
                    }
                    else {
                        const std::string& value = it->second;

                        client.output_buffer += "$";
                        client.output_buffer += std::to_string(value.size());
                        client.output_buffer += "\r\n";
                        client.output_buffer += value;
                        client.output_buffer += "\r\n";
                    }
                }
            }
            else if (command == "DEL") {
                if (args.size() < 2) {
                    client.output_buffer += "-ERR wrong number of arguments for 'del' command\r\n";
                }
                else {
                    std::size_t deleted = 0;

                    for (std::size_t i = 1; i < args.size(); i++) {
                        deleted += server.database.erase(args[i]);
                    }
                    client.output_buffer += ":";
                    client.output_buffer += std::to_string(deleted) ;
                    client.output_buffer += "\r\n";
                }
            }
            else {
                client.output_buffer += "-ERR unknown command\r\n";
            }
        }
        if (pending_output_size(client) > MAX_CLIENT_OUTPUT_BUFFER) {
                std::cerr << "Client Output buffer limit exceeded" << std::endl;
                return false;
            }
        
        client.input_buffer.erase(0, consumed);
        update_read_pause_state(client);
        if (client.readPaused) {
            break;
        }
    }

    return true;
}

WriteStatus flush_output(int fd, ClientState& client) {
    while (client.output_offset < client.output_buffer.size()) {

        const char* remainingData = client.output_buffer.data() + client.output_offset;

        const std::size_t remainingSize = client.output_buffer.size() - client.output_offset;

        ssize_t rv = send(fd, remainingData, remainingSize, MSG_NOSIGNAL);

        if (rv > 0) {
            client.output_offset += static_cast<std::size_t>(rv);
            continue;
        }

        if (rv == 0) {
            return WriteStatus::Error;
        }

        if (errno == EINTR) {
            continue;
        }

        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            return WriteStatus::WouldBlock;
        }

        return WriteStatus::Error;
    }

    client.output_buffer.clear();
    client.output_offset = 0;

    return WriteStatus::Drained;
}

bool has_pending_output(const ClientState& client) {
    return client.output_offset < client.output_buffer.size();
}


bool update_client_events(int epoll_fd, int client_fd, const ClientState& client) {
    epoll_event event{};

    event.events = EPOLLRDHUP;

    if (!client.readPaused) {
        event.events |= EPOLLIN;
    }
    if (has_pending_output(client)) {
        event.events |= EPOLLOUT;
    } 
    event.data.fd = client_fd;
    return epoll_ctl(epoll_fd, EPOLL_CTL_MOD, client_fd, &event) != -1;
}

int main() {
    int server_fd = socket(AF_INET, SOCK_STREAM, 0);

    if (server_fd == -1) {
        die("socket()");
    }

    int val = 1;

    if (setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR,
                   &val, sizeof(val)) == -1) {
        die("setsockopt()");
    }

    if (!set_nonblocking(server_fd)) {
        die("set_nonblocking()");
    }

    sockaddr_in addr{};

    addr.sin_family = AF_INET;
    addr.sin_port = htons(1234);
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

    if (bind(server_fd, reinterpret_cast<sockaddr*>(&addr),
             sizeof(addr)) == -1) {
        die("bind()");
    }

    if (listen(server_fd, SOMAXCONN) == -1) {
        die("listen()");
    }

    int epoll_fd = epoll_create1(EPOLL_CLOEXEC);

    if (epoll_fd == -1) {
        die("epoll_create1()");
    }

    epoll_event server_event{};

    server_event.events = EPOLLIN;
    server_event.data.fd = server_fd;

    if (epoll_ctl(epoll_fd, EPOLL_CTL_ADD,
                  server_fd, &server_event) == -1) {
        die("epoll_ctl(server_fd)");
    }

    epoll_event events[64]{};

    std::unordered_map<int, ClientState> clients;

    std::cout << "Server listening on port 1234\n";

    ServerState server;

    while (true) {

        int n = epoll_wait(epoll_fd, events, 64, -1);

        if (n == -1) {
            if (errno == EINTR) {
                continue;
            }

            die("epoll_wait()");
        }

        for (int i = 0; i < n; i++) {

            int ready_fd = events[i].data.fd;
            std::uint32_t ready_events = events[i].events;

            if (ready_fd == server_fd) {

                while (true) {

                    int client_fd = accept(
                        server_fd, nullptr, nullptr
                    );

                    if (client_fd == -1) {
                        if (errno == EINTR) {
                            continue;
                        }

                        if (errno == EAGAIN ||
                            errno == EWOULDBLOCK) {
                            break;
                        }

                        perror("accept()");
                        break;
                    }

                    if (!set_nonblocking(client_fd)) {
                        close(client_fd);
                        continue;
                    }

                    epoll_event client_event{};

                    client_event.events = EPOLLIN | EPOLLRDHUP;
                    client_event.data.fd = client_fd;

                    if (epoll_ctl(
                        epoll_fd,
                        EPOLL_CTL_ADD,
                        client_fd,
                        &client_event
                    ) == -1) {
                        perror("epoll_ctl(ADD)");
                        close(client_fd);
                        continue;
                    }

                    clients.emplace(client_fd, ClientState{});

                    std::cout << "Client connected: "
                              << client_fd << '\n';
                }

                continue;
            }

            auto it = clients.find(ready_fd);

            if (it == clients.end()) {
                continue;
            }

            ClientState& client = it->second;

            bool alive = true;

            if (ready_events & EPOLLERR) {
                int socket_error = 0;
                socklen_t error_size = sizeof(socket_error);

                if (getsockopt(ready_fd, SOL_SOCKET, SO_ERROR,
                               &socket_error, &error_size) == 0 &&
                    socket_error != 0) {
                    errno = socket_error;
                    perror("Socket error");
                }

                alive = false;
            }

            if (alive &&
                (ready_events & (EPOLLIN | EPOLLRDHUP | EPOLLHUP))) {

                char buffer[4096];

                while (true) {

                    std::size_t bytes_read = 0;

                    ReadStatus status = try_read(
                        ready_fd,
                        buffer,
                        sizeof(buffer),
                        bytes_read
                    );

                    if (status == ReadStatus::Data) {

                        if (client.input_buffer.size() > MAX_CLIENT_INPUT_BUFFER ||
                            bytes_read > MAX_CLIENT_INPUT_BUFFER - client.input_buffer.size()) {

                            std::cerr << "Client input buffer limit exceeded\n";
                            alive = false;
                            break;
                        }

                        client.input_buffer.append(buffer, bytes_read);

                        if (!process_input_buffer(client, ready_fd, server)) {
                            std::cerr << "Invalid client request\n";
                            alive = false;
                            break;
                        }
                        if (client.readPaused) {
                            break;
                        }

                        continue;
                    }

                    if (status == ReadStatus::WouldBlock) {
                        if (ready_events & EPOLLHUP) {
                            alive = false;
                        }

                        break;
                    }

                    if (status == ReadStatus::Closed) {
                        std::cout << "Client disconnected: "
                                  << ready_fd << '\n';
                        alive = false;
                        break;
                    }

                    if (status == ReadStatus::Error) {
                        perror("recv()");
                        alive = false;
                        break;
                    }
                }
            }

            if (alive) {

                bool was_paused = client.readPaused;

                if (has_pending_output(client)) {

                    WriteStatus write_status = flush_output(
                        ready_fd, client
                    );

                    if (write_status == WriteStatus::Error) {
                        std::cerr << "Failed to send response\n";
                        alive = false;
                    }
                }

                if (alive) {

                    update_read_pause_state(client);

                    if (was_paused && !client.readPaused) {

                        if (!process_input_buffer(client, ready_fd, server)) {
                            std::cerr << "Invalid buffered request\n";
                            alive = false;
                        }

                        if (alive) {
                            update_read_pause_state(client);
                        }
                    }
                }
            }
            if (!alive) {
                epoll_ctl(epoll_fd, EPOLL_CTL_DEL, ready_fd, nullptr);
            }
            if (!update_client_events(epoll_fd, ready_fd, client)) {

                perror("epoll_ctl(MOD)");

                epoll_ctl(
                    epoll_fd,
                    EPOLL_CTL_DEL,
                    ready_fd,
                    nullptr
                );

                close(ready_fd);
                clients.erase(it);
            }
        }
    }

    close(epoll_fd);
    close(server_fd);

    return 0;
}
