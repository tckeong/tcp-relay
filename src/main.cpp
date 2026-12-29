#include <iostream>

#include "relay_loop.hpp"

int main(int argc, char *argv[])
{
    if (argc != 3) {
        std::cerr << "Usage: " << argv[0] << " <IP_ADDRESS> <PORT>" << std::endl;
        return 1;
    }

    std::string ip_address = argv[1];
    std::string port       = argv[2];

    RelayLoop relay_loop(ip_address, port);
    relay_loop.start();

    return 0;
}
