#include "server.hpp"
#include "dispatcher.hpp"
#include "resp.hpp"
#include "persistence.hpp"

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
#include <sys/signalfd.h>
#include <filesystem>
#include <sys/timerfd.h>
#include <cstdint>

Server::Server(std::uint16_t port): port_(port) {}

Server::~Server() {
    cleanup();
}


bool Server::start() {
    if (running_ || server_fd_ != -1 || epoll_fd_ != -1 || signal_fd_ != -1 || timer_fd_ != -1) {
        std::cerr << "Server has already been started or initialized\n";
        return false;
    }

    auto fail_start = [this]() {
        cleanup();
        return false;
    };

    std::error_code ec;

    bool snapshot_exists = std::filesystem::exists(
        DEFAULT_SNAPSHOT_FILENAME,
        ec
    );

    if (ec) {
        std::cerr << "Failed to check snapshot file: " << ec.message() << '\n';
        return fail_start();
    }

    if (snapshot_exists) {
        if (!load_snapshot(database_, DEFAULT_SNAPSHOT_FILENAME)) {
            std::cerr << "Failed to load database snapshot\n";
            return fail_start();
        }

        std::cout << "Database snapshot loaded successfully\n";
    }
    else {
        std::cout << "No snapshot found. Starting with an empty database\n";
    }

    server_fd_ = socket(AF_INET, SOCK_STREAM, 0);

    if (server_fd_ == -1) {
        perror("socket");
        return fail_start();
    }

    int opt = 1;

    if (setsockopt(server_fd_,SOL_SOCKET,SO_REUSEADDR,&opt,sizeof(opt)) == -1) {
        perror("setsockopt");
        return fail_start();
    }

    if (!set_nonblocking(server_fd_)) {
        return fail_start();
    }

    sockaddr_in addr{};

    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons(port_);

    if (bind(server_fd_,reinterpret_cast<sockaddr*>(&addr),sizeof(addr)) == -1) {
        perror("bind");
        return fail_start();
    }

    if (listen(server_fd_, SOMAXCONN) == -1) {
        perror("listen");
        return fail_start();
    }

    epoll_fd_ = epoll_create1(EPOLL_CLOEXEC);

    if (epoll_fd_ == -1) {
        perror("epoll_create1");
        return fail_start();
    }

    timer_fd_ = timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK | TFD_CLOEXEC);

    if (timer_fd_ == -1) {
        return fail_start();
    }

    itimerspec timer_spec{}; 

    timer_spec.it_value.tv_sec = 0;
    timer_spec.it_value.tv_nsec = 100'000'000;
    timer_spec.it_interval = timer_spec.it_value;

    if (timerfd_settime(timer_fd_, 0, &timer_spec, nullptr) == -1) {
        return fail_start();
    }

    epoll_event timer_event{};

    timer_event.events = EPOLLIN;
    timer_event.data.fd = timer_fd_;

    if (epoll_ctl(epoll_fd_, EPOLL_CTL_ADD, timer_fd_, &timer_event) == -1) {
        return fail_start();
    }
    
    epoll_event server_event{};

    server_event.events = EPOLLIN;
    server_event.data.fd = server_fd_;

    if (epoll_ctl(epoll_fd_,EPOLL_CTL_ADD,server_fd_,&server_event) == -1) {
        perror("epoll_ctl server");
        return fail_start();
    }

    sigset_t signal_set;

    if (sigemptyset(&signal_set) == -1) {
        perror("sigemptyset");
        return fail_start();
    }

    if (sigaddset(&signal_set, SIGINT) == -1 ||
        sigaddset(&signal_set, SIGTERM) == -1) {
        perror("sigaddset");
        return fail_start();
    }

    if (sigprocmask(SIG_BLOCK,&signal_set,&old_signal_mask_) == -1) {
        perror("sigprocmask");
        return fail_start();
    }

    signal_mask_saved_ = true;

    signal_fd_ = signalfd(-1, &signal_set, SFD_NONBLOCK | SFD_CLOEXEC
    );

    if (signal_fd_ == -1) {
        perror("signalfd");
        return fail_start();
    }

    epoll_event signal_event{};

    signal_event.events = EPOLLIN;
    signal_event.data.fd = signal_fd_;

    if (epoll_ctl(epoll_fd_, EPOLL_CTL_ADD, signal_fd_, &signal_event) == -1) {
        perror("epoll_ctl signal");
        return fail_start();
    }

    running_ = true;

    std::cout << "MyRedis listening on port "
              << port_ << '\n';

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
    if (server_fd_ == -1 || epoll_fd_ == -1 || signal_fd_ == -1) {
        std::cerr << "Server has not been started\n";
        return;
    }

    constexpr int MAX_EVENTS = 64;

    epoll_event events[MAX_EVENTS]{};

    while (running_) {
        int n = epoll_wait(epoll_fd_, events, MAX_EVENTS, -1);

        if (n == -1) {
            if (errno == EINTR) {
                continue;
            }

            perror("epoll_wait");
            running_ = false;
            break;
        }

        for (int i = 0; i < n; i++) {
            int ready_fd = events[i].data.fd;

            std::uint32_t ready_events = events[i].events;

            if (ready_fd == signal_fd_) {
                signalfd_siginfo signal_info{};

                while (true) {
                    ssize_t bytes_read = read(
                        signal_fd_,
                        &signal_info,
                        sizeof(signal_info)
                    );

                    if (bytes_read == sizeof(signal_info)) {
                        if (signal_info.ssi_signo == SIGINT) {
                            std::cout << "Received SIGINT, shutting down...\n";
                        }
                        else if (signal_info.ssi_signo == SIGTERM) {
                            std::cout << "Received SIGTERM, shutting down...\n";
                        }

                        running_ = false;
                        break;
                    }

                    if (bytes_read == -1 && errno == EINTR) {
                        continue;
                    }

                    if (bytes_read == -1 &&
                        (errno == EAGAIN || errno == EWOULDBLOCK)) {
                        break;
                    }

                    if (bytes_read == -1) {
                        perror("read signalfd");
                    }
                    else {
                        std::cerr << "Unexpected signalfd read size\n";
                    }
                    running_ = false;
                    break;
                }
                if (!running_) {
                    break;
                }
                continue;
            }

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

                    if (epoll_ctl(epoll_fd_,EPOLL_CTL_ADD,client_fd,&client_event) == -1) {
                        perror("epoll_ctl ADD");
                        close(client_fd);
                        continue;
                    }

                    clients_.emplace(client_fd, ClientState{});

                    std::cout << "Client Connected: " << client_fd << std::endl;
                }

                continue;
            }

            if (ready_fd == timer_fd_) {
                std::uint64_t expirations = 0;
                std::size_t bytes_read = read(timer_fd_, &expirations, sizeof(expirations));
                database_.active_expire(100);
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

                if (getsockopt(ready_fd,SOL_SOCKET,SO_ERROR,&socket_error,&error_size) == -1) {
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
                    ReadStatus status = try_read(ready_fd,buffer,sizeof(buffer),bytes_read);

                    if (status == ReadStatus::Data) {
                        if (client.input_buffer.size() > MAX_CLIENT_INPUT_BUFFER ||
                            bytes_read > MAX_CLIENT_INPUT_BUFFER - client.input_buffer.size()) {

                            std::cerr << "Client input buffer limit exceeded\n";
                            alive = false;
                            break;
                        }

                        client.input_buffer.append(buffer, bytes_read);

                        if (!process_input_buffer(client, ready_fd)) {
                            std::cerr << "Invalid Client Request\n";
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
                        std::cout << "Client Disconnected "
                                  << ready_fd << '\n';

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

            if (alive && has_pending_output(client)) {
                WriteStatus write_status = flush_output(ready_fd, client);

                if (write_status == WriteStatus::Error) {
                    std::cerr << "Failed to send response\n";
                    alive = false;
                }
            }

            if (alive) {
                update_read_pause_state(client);

                if (was_paused && !client.readPaused) {
                    if (!process_input_buffer(client, ready_fd)) {
                        std::cerr << "Invalid buffered request\n";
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

    if (!save_snapshot(database_, DEFAULT_SNAPSHOT_FILENAME)) {
        std::cerr << "Failed to save snapshot\n";
    }
    else {
        std::cout << "Successfully saved snapshot\n";
    }

    cleanup();
}

void Server::cleanup() {
    running_ = false;

    for (const auto& it : clients_) {
        if (close(it.first) == -1) {
            perror("close client");
        }
    }

    clients_.clear();

    if (signal_fd_ != -1) {
        if (close(signal_fd_) == -1) {
            perror("close signal_fd_");
        }
        signal_fd_ = -1;
    }

    if (epoll_fd_ != -1) {
        if (close(epoll_fd_) == -1) {
            perror("close epoll_fd_");
        }
        epoll_fd_ = -1;
    }

    if (server_fd_ != -1) {
        if (close(server_fd_) == -1) {
            perror("close server_fd_");
        }
        server_fd_ = -1;
    }

    if (signal_mask_saved_) {
        if (sigprocmask(SIG_SETMASK,&old_signal_mask_,nullptr) == -1) {
            perror("sigprocmask restore");
        }
        else {
            signal_mask_saved_ = false;
        }
    }
    if (timer_fd_ != -1) {
        close(timer_fd_);
        timer_fd_ = -1;
    }
}