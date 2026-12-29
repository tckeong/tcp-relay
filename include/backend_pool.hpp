#ifndef BACKEND_POOL_HPP
#define BACKEND_POOL_HPP

#include <vector>
#include <string>
#include <unistd.h>
#include <arpa/inet.h>
#include <stdexcept>
#include <unordered_map>

#include "types.hpp"

enum class BackendPolicy {
    RoundRobin,
    LeastConnections,
};

static const std::vector<std::pair<std::string, int>> backend_addresses = {
    {"127.0.0.1", 8081},
    {"127.0.0.1", 8082},
    {"127.0.0.1", 8083},
};

class BackendPool
{
public:
    BackendPool(BackendPolicy policy_)
        : policy(policy_),
          backend_connections(backend_addresses.size(), 0) {};

    BackendPool(const BackendPool &)            = delete;
    BackendPool &operator=(const BackendPool &) = delete;

    ~BackendPool() = default;

    int get_next_backend_fd();

    void connect_to_backend(const int backend_fd)
    {
        if (!backend_fd_map.contains(backend_fd)) {
            throw std::invalid_argument("Invalid backend file descriptor");
        }

        u32 index = backend_fd_map[backend_fd];
        backend_connections[index]++;
    }

    void disconnect_from_backend(const int backend_fd)
    {
        if (!backend_fd_map.contains(backend_fd)) {
            throw std::invalid_argument("Invalid backend file descriptor");
        }

        u32 index = backend_fd_map[backend_fd];
        if (index >= backend_connections.size()) {
            throw std::out_of_range("Invalid backend index");
        }

        if (backend_connections[index] > 0) {
            backend_connections[index]--;
        }

        backend_fd_map.erase(backend_fd);
    }

private:
    BackendPolicy                policy;
    std::vector<int>             backend_connections;
    std::unordered_map<int, int> backend_fd_map;

    u32 current_index{0};

    int create_backend_connection(const u32 index);
};

#endif // BACKEND_POOL_HPP