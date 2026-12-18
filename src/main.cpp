#include "server.hpp"

int main() {
    Server server(1234);

    if (!server.start()) {
        return 1;
    }

    server.run();

    return 0;
}