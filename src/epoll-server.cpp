#include <fcntl.h>
#include <cstdio>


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