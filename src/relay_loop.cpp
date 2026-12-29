#include "relay_loop.hpp"

#include <print>
#include <iostream>

void RelayLoop::start()
{
    std::print("Start listening...\n");
    start_listening();

    poller.add(listen_fd, EPOLLIN);

    while (true) {
        for (const auto &event : poller.wait()) {
            if (event.data.fd == listen_fd) {
                handle_new_connection();
            } else {
                int fd = event.data.fd;

                if (!fd_to_sessions_index_map.contains(fd)) {
                    std::cerr << "Unknown file descriptor: " << fd << std::endl;
                    continue;
                }

                u64 session_index = fd_to_sessions_index_map[fd];

                if (!sessions.contains(session_index)) {
                    std::cerr << "Unknown session index: " << session_index << std::endl;
                    continue;
                }

                Session  &session    = sessions.at(session_index);
                const int client_fd  = session.get_client_fd();
                const int backend_fd = session.get_backend_fd();

                if (session.on_ready(fd)) {
                    poller.modify(client_fd, session.interest(client_fd));
                    poller.modify(backend_fd, session.interest(backend_fd));
                } else {
                    const int client_fd  = session.get_client_fd();
                    const int backend_fd = session.get_backend_fd();

                    poller.remove(client_fd);
                    poller.remove(backend_fd);
                    backend_pool.disconnect_from_backend(backend_fd);

                    fd_to_sessions_index_map.erase(client_fd);
                    fd_to_sessions_index_map.erase(backend_fd);
                    sessions.erase(session_index);

                    poller.modify(listen_fd, EPOLLIN);
                }
            }
        }
    }
}

void RelayLoop::start_listening()
{
    if (listen_fd != -1) {
        return;
    }

    listen_fd = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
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

void RelayLoop::handle_new_connection()
{
    sockaddr_in client_addr{};
    socklen_t   client_addr_len = sizeof(client_addr);

    int client_fd = accept(listen_fd, reinterpret_cast<sockaddr *>(&client_addr), &client_addr_len);
    if (client_fd == -1) {
        if (errno == EINTR || errno == EAGAIN || errno == ECONNABORTED) {
            return;
        } else {
            throw std::runtime_error("Failed to accept connection");
        }
    }

    int backend_fd = backend_pool.get_next_backend_fd();

    if (backend_fd == -1) {
        std::cerr << "Failed to connect to backend server. Closing client connection." << std::endl;
        close(client_fd);
        return;
    }

    u64 session_index = next_session_index++;

    sessions.try_emplace(session_index, client_fd, backend_fd);
    fd_to_sessions_index_map[client_fd]  = session_index;
    fd_to_sessions_index_map[backend_fd] = session_index;

    poller.add(client_fd, sessions.at(session_index).interest(client_fd));
    poller.add(backend_fd, sessions.at(session_index).interest(backend_fd));

    if (sessions.size() >= MAX_SESSIONS) {
        std::cerr << "Maximum number of sessions reached. New connections will be rejected."
                  << std::endl;
        poller.modify(listen_fd, 0);
    }
}