#include "relay_loop.hpp"

#include <print>
#include <iostream>

void RelayLoop::start()
{
    std::print("Start listening...\n");
    start_listening();

    while (true) {
        sockaddr_in client_addr{};
        socklen_t   client_addr_len = sizeof(client_addr);

        int client_fd =
            accept(listen_fd, reinterpret_cast<sockaddr *>(&client_addr), &client_addr_len);
        if (client_fd == -1) {
            if (errno == EINTR || errno == ECONNABORTED) {
                continue;
            } else {
                throw std::runtime_error("Failed to accept connection");
            }
        }

        int backend_fd = backend_pool.get_next_backend_fd();

        if (backend_fd == -1) {
            std::cerr << "Failed to connect to backend server. Closing client connection."
                      << std::endl;
            close(client_fd);
            continue;
        }

        backend_pool.connect_to_backend(backend_fd);
        sessions.try_emplace(client_fd, client_fd, backend_fd);
        sessions.at(client_fd).run();
        backend_pool.disconnect_from_backend(backend_fd);
        sessions.erase(client_fd);
    }
}

void RelayLoop::start_listening()
{
    if (listen_fd != -1) {
        return;
    }

    listen_fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (listen_fd == -1) {
        throw std::runtime_error("Failed to create socket");
    }

    const int optval = 1;
    if (setsockopt(listen_fd, SOL_SOCKET, SO_REUSEADDR, &optval, sizeof(optval)) == -1) {
        throw std::runtime_error("Failed to set socket options");
    }

    if (bind(listen_fd, reinterpret_cast<sockaddr *>(&listen_addr), sizeof(listen_addr)) == -1) {
        throw std::runtime_error("Failed to bind socket");
    }

    if (listen(listen_fd, SOMAXCONN) == -1) {
        throw std::runtime_error("Failed to listen on socket");
    }
}