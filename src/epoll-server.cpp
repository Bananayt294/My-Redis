#include <iostream>
#include <string>
#include <cstdint>
#include <cstddef>
#include <cerrno>
#include <cstdlib>
#include <cstdio>

#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/epoll.h>
#include <unordered_map>

enum class ReadStatus {
    Data,
    WouldBlock,
    Closed,
    Error
};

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


int main()
{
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

    epoll_event event{};

    event.events = EPOLLIN || EPOLLRDHUP;
    event.data.fd = server_fd;

    if (epoll_ctl(epoll_fd, EPOLL_CTL_ADD, server_fd, &event) == -1) {
        die("epoll_ctl()");
    }

    epoll_event events[64];
    std::cout << "Listening socket registered with epoll\n";
    while(true) {
        int n = epoll_wait(epoll_fd, events, 64, -1);
        if (n == -1) {
            if (errno == EINTR) {
                continue;
            }
            die("epoll_wait()");
        }
        for (int i = 0; i < n; i++) {
            int ready_fd = events[i].data.fd;
            if (ready_fd == server_fd) {
                while(true){
                    int client_fd = accept(ready_fd, nullptr, nullptr);
                    if (client_fd == -1) {
                        if (errno == EINTR) {
                            continue;
                        }

                        if (errno == EAGAIN || errno == EWOULDBLOCK) {
                            break;
                        }
                        die("accept()");
                    }
                    if (!set_nonblocking(client_fd)) {
                        close(client_fd);
                        continue;
                    }
                    epoll_event event{};
                    event.events = EPOLLIN;
                    event.data.fd = client_fd;
                    if(epoll_ctl(epoll_fd, EPOLL_CTL_ADD, client_fd, &event) == -1) {
                        perror("epoll_ctl(client_fd)");
                        close(client_fd);
                        continue;
                    }
                } 
            }
            else {
                char buffer [4096];
                std::size_t bytes_read = 0;

                ReadStatus status = try_read(ready_fd, buffer, sizeof(buffer), bytes_read);
                switch(status) {
                    case ReadStatus::Data:
                        std::cout << "Client" << ready_fd << "Sent: " << std::endl; 
                        std::cout.write(buffer, bytes_read);
                        std::cout << '\n';
                        break;
                    case ReadStatus::WouldBlock:
                        break;
                    
                    case ReadStatus::Closed:
                        std::cout << "Client" << ready_fd << "disconnected" << std::endl;
                        epoll_ctl(epoll_fd, EPOLL_CTL_DEL, ready_fd, nullptr);
                        close(ready_fd);
                        break;
                    case ReadStatus::Error:
                        perror("recv()");
                        epoll_ctl(epoll_fd, EPOLL_CTL_DEL, ready_fd, nullptr);
                        close(ready_fd);
                        break;
                }
            }
        }
    }

    return 0;
}
