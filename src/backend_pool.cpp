#include "backend_pool.hpp"

#include <algorithm>
#include <cerrno>

int BackendPool::get_next_backend_fd()
{
    switch (policy) {
        case BackendPolicy::RoundRobin:
            current_index = (current_index + 1) % backend_connections.size();
            break;

        case BackendPolicy::LeastConnections:
            current_index = std::distance(
                backend_connections.begin(),
                std::min_element(backend_connections.begin(), backend_connections.end()));
            break;
    }

    return create_backend_connection(current_index);
}

int BackendPool::create_backend_connection(const u32 index)
{
    if (index >= backend_connections.size()) {
        return -1;
    }

    const auto &[ip, port] = backend_addresses[index];

    int backend_fd = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (backend_fd == -1) {
        return -1;
    }

    sockaddr_in backend_addr{};
    backend_addr.sin_family = AF_INET;
    backend_addr.sin_port   = htons(port);

    if (inet_pton(AF_INET, ip.c_str(), &backend_addr.sin_addr) <= 0) {
        close(backend_fd);
        return -1;
    }

    if (connect(backend_fd, reinterpret_cast<sockaddr *>(&backend_addr), sizeof(backend_addr)) ==
            -1 &&
        errno != EINPROGRESS) {
        close(backend_fd);
        return -1;
    }

    backend_fd_map[backend_fd] = index;
    return backend_fd;
}