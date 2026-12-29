#ifndef RELAY_LOOP_HPP
#define RELAY_LOOP_HPP

#include <arpa/inet.h>
#include <string>
#include <stdexcept>
#include <unistd.h>
#include <unordered_map>
#include "backend_pool.hpp"

#include "session.hpp"

class RelayLoop
{
public:
    RelayLoop(const std::string &ip_addr, const std::string &port)
    {
        listen_addr.sin_family = AF_INET;

        if (inet_pton(AF_INET, ip_addr.c_str(), &listen_addr.sin_addr) <= 0) {
            throw std::runtime_error("Invalid IP address: " + ip_addr);
        }

        try {
            listen_addr.sin_port = htons(std::stoi(port));
        } catch (const std::exception &e) {
            throw std::runtime_error("Invalid port: " + port);
        }
    };

    RelayLoop(const RelayLoop &)            = delete;
    RelayLoop &operator=(const RelayLoop &) = delete;

    ~RelayLoop()
    {
        if (listen_fd != -1) {
            close(listen_fd);
        }
    };

    void start();

private:
    sockaddr_in                      listen_addr{};
    int                              listen_fd{-1};
    BackendPool                      backend_pool{BackendPolicy::RoundRobin};
    std::unordered_map<int, Session> sessions;

    void start_listening();
};

#endif // RELAY_LOOP_HPP