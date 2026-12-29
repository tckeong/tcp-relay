#ifndef POLLER_HPP
#define POLLER_HPP

#include <sys/epoll.h>
#include <stdexcept>
#include <unistd.h>
#include <array>
#include <span>
#include <unordered_set>

class Poller
{
public:
    Poller()
        : epoll_fd(epoll_create1(0))
    {
        if (epoll_fd == -1) {
            throw std::runtime_error("Failed to create epoll instance");
        }
    }

    Poller(const Poller &)            = delete;
    Poller &operator=(const Poller &) = delete;

    ~Poller()
    {
        if (epoll_fd != -1) {
            close(epoll_fd);
        }
    }

    void add(int fd, uint32_t events)
    {
        control(EPOLL_CTL_ADD, fd, events);
        registered_fds.insert(fd);
    }

    void modify(int fd, uint32_t events)
    {
        if (events == 0) {
            remove(fd);
        } else if (!registered_fds.contains(fd)) {
            add(fd, events);
        } else {
            control(EPOLL_CTL_MOD, fd, events);
        }
    }

    void remove(int fd)
    {
        if (!registered_fds.contains(fd)) {
            return;
        }

        control(EPOLL_CTL_DEL, fd, 0);
        registered_fds.erase(fd);
    }

    std::span<const epoll_event> wait(int timeout_ms = -1)
    {
        const int num_events =
            epoll_wait(epoll_fd, ready_events.data(), ready_events.size(), timeout_ms);

        if (num_events == -1) {
            if (errno == EINTR) {
                return {};
            }

            throw std::runtime_error("Failed to wait for epoll events");
        }

        return std::span<const epoll_event>(ready_events.data(), num_events);
    }

private:
    int                         epoll_fd{-1};
    std::array<epoll_event, 64> ready_events{};
    std::unordered_set<int>     registered_fds{};

    void control(int op, int fd, uint32_t events)
    {
        epoll_event event{};
        event.events  = events;
        event.data.fd = fd;

        if (epoll_ctl(epoll_fd, op, fd, &event) == -1) {
            throw std::runtime_error("Failed to control epoll instance");
        }
    }
};

#endif // POLLER_HPP