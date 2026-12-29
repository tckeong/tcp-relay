#ifndef SESSION_HPP
#define SESSION_HPP

#include <unistd.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <cerrno>
#include <thread>

#include "types.hpp"
#include "params.hpp"

class Session
{
public:
    Session(int client_fd_, int backend_fd_)
        : client_fd(client_fd_),
          backend_fd(backend_fd_) {};

    Session(const Session &)            = delete;
    Session &operator=(const Session &) = delete;

    ~Session()
    {
        if (client_fd != -1) {
            close(client_fd);
        }

        if (backend_fd != -1) {
            close(backend_fd);
        }
    };

    bool run()
    {
        if (client_fd == -1 || backend_fd == -1) {
            return false;
        }

        auto stop_both = [&] {
            shutdown(client_fd, SHUT_RDWR);
            shutdown(backend_fd, SHUT_RDWR);
        };

        bool upstream_ok   = false;
        bool downstream_ok = false;

        std::jthread upstream_thread([&] {
            upstream_ok = forward_to(client_fd, backend_fd);
            if (!upstream_ok) {
                stop_both();
            }
        });

        std::jthread downstream_thread([&] {
            downstream_ok = forward_to(backend_fd, client_fd);
            if (!downstream_ok) {
                stop_both();
            }
        });

        upstream_thread.join();
        downstream_thread.join();

        return upstream_ok && downstream_ok;
    }

private:
    int client_fd;
    int backend_fd{-1};

    bool forward_to(int src_fd, int dest_fd)
    {
        u8 buffer[MAX_BUFFER_SIZE];

        while (true) {
            ssize_t bytes_read = recv(src_fd, buffer, sizeof(buffer), 0);

            if (bytes_read < 0) {
                if (errno == EINTR) {
                    continue; // Interrupted, try again
                }

                return false;
            } else if (bytes_read == 0) {
                shutdown(dest_fd, SHUT_WR); // Signal that no more data will be sent
                break;                      // Connection closed
            }

            if (!send_all(dest_fd, buffer, static_cast<u32>(bytes_read))) {
                return false;
            }
        }

        return true;
    }

    bool send_all(int dest_fd, const u8 *data, u32 size)
    {
        u32 total_sent = 0;

        while (total_sent < size) {
            ssize_t bytes_sent = send(dest_fd, data + total_sent, size - total_sent, MSG_NOSIGNAL);

            if (bytes_sent < 0) {
                if (errno == EINTR) {
                    continue; // Interrupted, try again
                }

                return false;
            }

            total_sent += static_cast<u32>(bytes_sent);
        }

        return true;
    }
};

#endif // SESSION_HPP