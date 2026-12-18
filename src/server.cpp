#include "server.hpp"
#include "dispatcher.hpp"
#include "resp.hpp"

#include <iostream>
#include <vector>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/epoll.h>
#include <cerrno>
#include <cstdio>

Server::Server(std::uint16_t port): port_(port) {};

Server::~Server() {
    for (const auto& entry : clients_) {
        close(entry.first);
    }
    if (epoll_fd_ != -1) {
        close(epoll_fd_);
    }
    if (server_fd_ != -1) {
        close(server_fd_);
    }
};

bool Server::start() {

    server_fd_ = socket(AF_INET, SOCK_STREAM, 0);

    if (server_fd_ == -1) {
        perror("socket");
        return false;
    }

    int opt = 1;

    if (setsockopt(server_fd_,SOL_SOCKET,SO_REUSEADDR,&opt,sizeof(opt)) == -1) {
        perror("setsockopt");
        close(server_fd_);
        server_fd_ = -1;
        return false;
    }

    if (!set_nonblocking(server_fd_)) {
        close(server_fd_);
        server_fd_ = -1;
        return false;
    }

    sockaddr_in addr{};

    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons(port_);

    if (bind(
            server_fd_,
            reinterpret_cast<sockaddr*>(&addr),
            sizeof(addr)
        ) == -1) {

        perror("bind");
        close(server_fd_);
        server_fd_ = -1;
        return false;
    }

    if (listen(server_fd_, SOMAXCONN) == -1) {
        perror("listen");
        close(server_fd_);
        server_fd_ = -1;
        return false;
    }

    epoll_fd_ = epoll_create1(EPOLL_CLOEXEC);

    if (epoll_fd_ == -1) {
        perror("epoll_create1");
        close(server_fd_);
        server_fd_ = -1;
        return false;
    }

    epoll_event server_event{};

    server_event.events = EPOLLIN;
    server_event.data.fd = server_fd_;

    if (epoll_ctl(epoll_fd_, EPOLL_CTL_ADD, server_fd_, &server_event) == -1) {

        perror("epoll_ctl");

        close(epoll_fd_);
        close(server_fd_);

        epoll_fd_ = -1;
        server_fd_ = -1;

        return false;
    }

    std::cout << "MyRedis listening on port " << port_ << '\n';

    return true;
}


bool Server::set_nonblocking(int fd) {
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

std::size_t Server::pending_output_size(const ClientState& client){
    return client.output_buffer.size() - client.output_offset;
}

void Server::update_read_pause_state(ClientState& client) {
    std::size_t pending = pending_output_size(client);
    if (!client.readPaused && pending >= HIGH_WATERMARK) {
        client.readPaused = true;
    }
    else if (client.readPaused && pending <= LOW_WATERMARK) {
        client.readPaused = false;
    }
}

ReadStatus Server::try_read(int fd, char* buffer, std::size_t capacity, std::size_t& bytes_read) {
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

bool Server::process_input_buffer(ClientState& client, int fd) {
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

        std::string response;

        dispatch_command(
            args,
            database_,
            response
        );

        client.output_buffer += response;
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

WriteStatus Server::flush_output(int fd, ClientState& client) {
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

bool Server::has_pending_output(const ClientState& client) {
    return client.output_offset < client.output_buffer.size();
}


bool Server::update_client_events(int epoll_fd, int client_fd, const ClientState& client) {
    epoll_event event{};

    event.events = 0;

    if (!client.readPaused) {
        event.events |= EPOLLIN | EPOLLRDHUP;
    }
    if (has_pending_output(client)) {
        event.events |= EPOLLOUT;
    }
    event.data.fd = client_fd;
    return epoll_ctl(epoll_fd, EPOLL_CTL_MOD, client_fd, &event) != -1;
}


void Server::run() {
    if (server_fd_ == -1 || epoll_fd_ == -1) {
        std::cerr << "Server has not been started" << std::endl;
        return;
    }
    
    constexpr int MAX_EVENTS = 64;

    epoll_event events[MAX_EVENTS]{};

    while (true) {
        int n = epoll_wait(epoll_fd_, events, MAX_EVENTS, -1);
        if (n == -1) {
            if (errno == EINTR) {
                continue;
            }
            perror("epoll_wait");
            return;
        }

        for (int i = 0; i < n; i++) {
            int ready_fd = events[i].data.fd;

            std::uint32_t ready_events = events[i].events;

            if (ready_fd == server_fd_) {
                while (true) {
                    int client_fd = accept(server_fd_, nullptr, nullptr);
                    if (client_fd == -1) {
                        if (errno == EINTR) {
                            continue;
                        }
                        if (errno == EAGAIN || errno == EWOULDBLOCK) {
                            break;
                        }
                        perror("accept");
                        break;
                    }
                    if (!set_nonblocking(client_fd)) {
                        close(client_fd);
                        continue;
                    }
                    
                    epoll_event client_event{};
                    client_event.events = EPOLLIN | EPOLLRDHUP;
                    client_event.data.fd = client_fd;
                    if (epoll_ctl(epoll_fd_, EPOLL_CTL_ADD, client_fd, &client_event) == -1) {
                        perror("epoll_ctl ADD");
                        close(client_fd);
                        continue;
                    }
                    clients_.emplace(client_fd, ClientState{});
                    std::cout << "Client Connected: " << client_fd << std::endl;
                }
                continue;
            }
            auto it = clients_.find(ready_fd);
            if (it == clients_.end()) {
                continue;
            }
            ClientState& client = it->second;
            bool alive = true;

            if (ready_events & EPOLLERR) {
                int socket_error = 0;
                socklen_t error_size = sizeof(socket_error);

                if (getsockopt(ready_fd, SOL_SOCKET, SO_ERROR, &socket_error, &error_size) == -1) {
                    perror("getsockopt");
                }
                else if (socket_error != 0) {
                    errno = socket_error;
                    perror("Socket error");
                }
                alive = false;
            }

            if (alive && !client.readPaused && (ready_events & (EPOLLIN | EPOLLRDHUP | EPOLLHUP))) {
                char buffer[4096];
                while (true) {
                    std::size_t bytes_read = 0;

                    ReadStatus status = try_read(ready_fd, buffer, sizeof(buffer), bytes_read);

                    if (status == ReadStatus::Data) {
                        if (client.input_buffer.size() > MAX_CLIENT_INPUT_BUFFER ||
                             bytes_read > MAX_CLIENT_INPUT_BUFFER - client.input_buffer.size()) {
                                std::cerr << "Client input buffer limit exceeded" << std::endl;
                                alive = false;
                                break;
                            }
                            client.input_buffer.append(buffer, bytes_read);
                            if (!process_input_buffer(client, ready_fd)) {
                                std::cerr << "Invalid Client Request" << std::endl;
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
                        std::cout << "Client Disconnected" << ready_fd << std::endl;
                        alive = false;
                        break;
                    }
                    if (status == ReadStatus::Error) {
                        perror("recv");
                        alive = false;
                        break;
                    }
                }
            }
            bool was_paused = client.readPaused;
            if (alive) {
                if (has_pending_output(client)) {
                    WriteStatus write_status = flush_output(ready_fd, client);
                    if (write_status == WriteStatus::Error) {
                        std::cerr << "Failed to send response" << std::endl;
                        alive = false;
                    }
                }
            }

            if (alive) {
                update_read_pause_state(client);
                if (was_paused && !client.readPaused) {
                    if (!process_input_buffer(client, ready_fd)) {
                        std::cerr << "Invalid buffered request" << std::endl;
                        alive = false;
                    }
                    if (alive) {
                        update_read_pause_state(client);
                    }
                }
            }

            if (!alive) {
                epoll_ctl(epoll_fd_, EPOLL_CTL_DEL, ready_fd, nullptr);
                close(ready_fd);
                clients_.erase(it);
                continue;
            }

            if (!update_client_events(epoll_fd_, ready_fd, client)) {
                perror("epoll_ctl MOD");
                epoll_ctl(epoll_fd_, EPOLL_CTL_DEL, ready_fd, nullptr);
                close(ready_fd);
                clients_.erase(it);
            }
        }
    }
}