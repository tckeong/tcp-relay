#ifndef SESSION_HPP
#define SESSION_HPP

#include <unistd.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <cerrno>
#include <sys/epoll.h>

#include "types.hpp"
#include "params.hpp"

struct Stream {
    int  src_fd;
    int  dest_fd;
    u8   buffer[MAX_BUFFER_SIZE];
    u32  begin{0};
    u32  end{0};
    bool eof{false};
    bool done{false}; // shutdown(dest_fd, SHUT_WR) has been called

    bool pending() const { return begin < end; }
    bool can_read() const { return !eof && !pending(); }

    Stream(int src_fd_, int dest_fd_)
        : src_fd(src_fd_),
          dest_fd(dest_fd_) {};
};

class Session
{
public:
    Session(int client_fd_, int backend_fd_)
        : client_fd(client_fd_),
          backend_fd(backend_fd_),
          client_stream(client_fd_, backend_fd_),
          backend_stream(backend_fd_, client_fd_) {};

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

    bool on_ready(int fd)
    {
        const bool is_client       = (fd == client_fd);
        Stream    &incoming_stream = is_client ? client_stream : backend_stream;
        Stream    &outgoing_stream = is_client ? backend_stream : client_stream;

        if (connecting) {
            if (is_client) {
                return true;
            }

            if (!finish_connect()) {
                return false;
            }
        }

        if (outgoing_stream.pending() && !flush(outgoing_stream)) {
            return false;
        }

        if (incoming_stream.can_read() && !fill(incoming_stream)) {
            return false;
        }

        return !incoming_stream.done || !outgoing_stream.done;
    }

    u32 interest(int fd) const
    {
        const bool    is_client       = (fd == client_fd);
        const Stream &incoming_stream = is_client ? client_stream : backend_stream;
        const Stream &outgoing_stream = is_client ? backend_stream : client_stream;

        if (connecting) {
            return is_client ? 0 : u32{EPOLLOUT};
        }

        u32 events = 0;

        if (incoming_stream.can_read()) {
            events |= EPOLLIN;
        }

        if (outgoing_stream.pending()) {
            events |= EPOLLOUT;
        }

        return events;
    }

    int get_client_fd() const { return client_fd; }
    int get_backend_fd() const { return backend_fd; }

private:
    int  client_fd;
    int  backend_fd{-1};
    bool connecting{true};

    Stream client_stream;
    Stream backend_stream;

    bool finish_connect()
    {
        int       error     = 0;
        socklen_t error_len = sizeof(error);

        if (getsockopt(backend_fd, SOL_SOCKET, SO_ERROR, &error, &error_len) == -1 || error != 0) {
            return false;
        }

        connecting = false;
        return true;
    }

    bool fill(Stream &stream)
    {
        const ssize_t bytes_read =
            recv(stream.src_fd, stream.buffer, MAX_BUFFER_SIZE, MSG_DONTWAIT);

        if (bytes_read < 0) {
            return errno == EINTR || errno == EAGAIN ||
                   errno == EWOULDBLOCK; // No data available, try again later
        }

        stream.begin = 0;
        stream.end   = static_cast<u32>(bytes_read);
        stream.eof   = (bytes_read == 0);

        return flush(stream); // Attempt to flush the data immediately after reading
    }

    bool flush(Stream &stream)
    {
        while (stream.pending()) {
            ssize_t bytes_sent = send(stream.dest_fd, stream.buffer + stream.begin,
                                      stream.end - stream.begin, MSG_DONTWAIT | MSG_NOSIGNAL);

            if (bytes_sent < 0) {
                if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK) {
                    return true; // No data sent, try again later
                }

                return false; // Error occurred
            }

            stream.begin += static_cast<u32>(bytes_sent);
        }

        stream.begin = 0;
        stream.end   = 0;

        if (stream.eof && !stream.done) {
            shutdown(stream.dest_fd, SHUT_WR);
            stream.done = true;
        }

        return true;
    }
};

#endif // SESSION_HPP