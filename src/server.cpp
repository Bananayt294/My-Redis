
#include <sys/epoll.h>
#include <iostream>
#include <string>
#include <cstdint>
#include <cerrno>
#include <cstdlib>
#include <cstring>

#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>

constexpr std::size_t kMaxMessage = 4096;

[[noreturn]] void die(const char* message)
{
    std::cerr << message << ": " << std::strerror(errno) << '\n';
    std::exit(EXIT_FAILURE);
}

bool read_full(int fd, void* destination, std::size_t size)
{
    auto* buffer = static_cast<char*>(destination);

    while (size > 0) {
        ssize_t rv = ::read(fd, buffer, size);

        if (rv == 0) {
            return false;
        }

        if (rv < 0) {
            if (errno == EINTR) {
                continue;
            }
            return false;
        }

        const auto bytes_read = static_cast<std::size_t>(rv);

        size -= bytes_read;
        buffer += bytes_read;
    }

    return true;
}

bool write_all(int fd, const void* source, std::size_t size)
{
    const auto* buffer = static_cast<const char*>(source);

    while (size > 0) {
        ssize_t rv = ::send(fd, buffer, size, MSG_NOSIGNAL);

        if (rv <= 0) {
            if (rv < 0 && errno == EINTR) {
                continue;
            }
            return false;
        }

        const auto bytes_written = static_cast<std::size_t>(rv);

        size -= bytes_written;
        buffer += bytes_written;
    }

    return true;
}

bool one_request(int client_fd)
{
    std::uint32_t net_len{};

    if (!read_full(client_fd, &net_len, sizeof(net_len))) {
        return false;
    }

    const std::uint32_t len = ntohl(net_len);

    if (len > kMaxMessage) {
        std::cerr << "Message too long\n";
        return false;
    }

    std::string request(len, '\0');

    if (!read_full(client_fd, request.data(), request.size())) {
        std::cerr << "Failed to read message body\n";
        return false;
    }

    std::cout << "Client says: " << request << '\n';

    const std::string reply = "world";

    const std::uint32_t reply_len =
        htonl(static_cast<std::uint32_t>(reply.size()));

    if (!write_all(client_fd, &reply_len, sizeof(reply_len))) {
        return false;
    }

    if (!write_all(client_fd, reply.data(), reply.size())) {
        return false;
    }

    return true;
}

int main() {
    int epoll_fd = epoll_create1(EPOLL_CLOEXEC);

    if (epoll_fd == -1) {
        die("epoll_create1()");
    }
    
    int fd = socket(AF_INET, SOCK_STREAM, 0);

    if (fd == -1) {
        die("socket()");
    }

    int val = 1;

    if (setsockopt(fd, SOL_SOCKET, SO_REUSEADDR,
                   &val, sizeof(val)) == -1) {
        die("setsockopt()");
    }

    sockaddr_in addr{};

    addr.sin_family = AF_INET;
    addr.sin_port = htons(1234);
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

    if (bind(fd, reinterpret_cast<sockaddr*>(&addr),
             sizeof(addr)) == -1) {
        die("bind()");
    }

    if (listen(fd, SOMAXCONN) == -1) {
        die("listen()");
    }

    std::cout << "Server listening on port 1234\n";

    while (true){
        int client_fd = accept(fd, nullptr, nullptr);

        if (client_fd == -1) {
            if (errno == EINTR) {
                continue;
            }
            std::cout << "Client Disconnected" << std::endl;
            die("accept()");
        }

        while(one_request(client_fd)){
        };

        std::cout << "Connection still open. Press Enter to disconnect.\n";
        std::cin.get();

        close(client_fd);
    }
    close(fd);
    return 0;
}
