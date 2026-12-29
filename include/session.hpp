#ifndef SESSION_HPP
#define SESSION_HPP

#include <unistd.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <cerrno>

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

    enum class Status { Open, SourceEof, Finished };

    Status on_readable(int src_fd)
    {
        const bool from_client = (src_fd == client_fd);
        const int  dest_fd     = from_client ? backend_fd : client_fd;

        u8            buffer[MAX_BUFFER_SIZE];
        const ssize_t bytes_read = recv(src_fd, buffer, sizeof(buffer), MSG_DONTWAIT);

        if (bytes_read < 0) {
            if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK) {
                return Status::Open; // No data available, try again later
            }

            return Status::Finished; // Error occurred
        } else if (bytes_read == 0) {
            if ((from_client && client_eof) || (!from_client && backend_eof)) {
                return Status::Finished;
            }

            if (from_client) {
                client_eof = true;
            } else {
                backend_eof = true;
            }

            shutdown(dest_fd, SHUT_WR); // Signal that no more data will be sent
            return client_eof && backend_eof ? Status::Finished : Status::SourceEof;
        }

        return send_all(dest_fd, buffer, static_cast<u32>(bytes_read)) ? Status::Open
                                                                       : Status::Finished;
    }

    int get_client_fd() const { return client_fd; }
    int get_backend_fd() const { return backend_fd; }

private:
    int client_fd;
    int backend_fd{-1};

    bool client_eof{false};
    bool backend_eof{false};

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