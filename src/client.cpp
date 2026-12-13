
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

constexpr std::size_t kMaxMessage = 4096;

void die(const char* msg)
{
    perror(msg);
    exit(EXIT_FAILURE);
}

bool read_full(int fd, void* destination, std::size_t size)
{
    char* buffer = static_cast<char*>(destination);

    while (size > 0) {
        ssize_t rv = recv(fd, buffer, size, 0);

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
    const char* buffer = static_cast<const char*>(source);

    while (size > 0) {
        ssize_t rv = send(fd, buffer, size, MSG_NOSIGNAL);

        if (rv < 0) {
            if (errno == EINTR) {
                continue;
            }

            return false;
        }

        if (rv == 0) {
            return false;
        }

        const auto bytes_written = static_cast<std::size_t>(rv);

        size -= bytes_written;
        buffer += bytes_written;
    }

    return true;
}

bool query(int fd, const std::string& text)
{
    if (text.size() > kMaxMessage) {
        std::cerr << "Message too long\n";
        return false;
    }

    const std::uint32_t net_len = htonl(static_cast<std::uint32_t>(text.size()));

    if (!write_all(fd, &net_len, sizeof(net_len))) {
        std::cerr << "Failed to write message length\n";
        return false;
    }

    if (!write_all(fd, text.data(), text.size())) {
        std::cerr << "Failed to write message\n";
        return false;
    }

    std::uint32_t response_net_len{};

    if (!read_full(fd, &response_net_len, sizeof(response_net_len))) {
        std::cerr << "Failed to read response length\n";
        return false;
    }

    const std::uint32_t response_len = ntohl(response_net_len);

    if (response_len > kMaxMessage) {
        std::cerr << "Response too long\n";
        return false;
    }

    std::string response(response_len, '\0');

    if (!read_full(fd, response.data(), response.size())) {
        std::cerr << "Failed to read response body\n";
        return false;
    }

    std::cout << "Server says: " << response << '\n';

    return true;
}

int main()
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);

    if (fd == -1) {
        die("socket()");
    }

    sockaddr_in addr{};

    addr.sin_family = AF_INET;
    addr.sin_port = htons(1234);
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

    if (connect(fd, reinterpret_cast<sockaddr*>(&addr),
                sizeof(addr)) == -1) {
        die("connect()");
    }

    const std::string messages[] = {
        "Hello1",
        "Hello2",
        "Hello3",
    };

    for (auto& message : messages){
        if (!query(fd, message)) {
            close(fd);
            return EXIT_FAILURE;
        }
    }

    std::cout << "Connection open. Press Enter to disconnect.\n";
    std::cin.get();

    close(fd);

    return EXIT_SUCCESS;
}
