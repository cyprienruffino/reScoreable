// Which end of the pen is near the screen, from the digitizer: Qt delivers
// the pen as mouse events, the same for both ends. A thread follows the
// digitizer's BTN_TOOL_RUBBER and BTN_TOOL_PEN.
#pragma once

#include <atomic>
#include <climits>
#include <string>
#include <thread>
#include <vector>

#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <unistd.h>

class PenTool {
public:
    PenTool()
    {
        for (int i = 0; i < 32 && m_fd == -1; i++) {
            const std::string path = "/dev/input/event" + std::to_string(i);
            const int fd = ::open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
            if (fd == -1) {
                continue;
            }
            if (hasKey(fd, BTN_TOOL_PEN) && hasKey(fd, BTN_TOOL_RUBBER)) {
                m_fd = fd;
            } else {
                ::close(fd);
            }
        }
        if (m_fd != -1) {
            m_thread = std::thread([this] { run(); });
        }
    }

    ~PenTool()
    {
        m_stop = true;
        if (m_thread.joinable()) {
            m_thread.join();
        }
        if (m_fd != -1) {
            ::close(m_fd);
        }
    }

    // Whether the eraser end is the one near the screen
    bool eraser() const { return m_eraser; }

private:
    static bool hasKey(int fd, int key)
    {
        std::vector<unsigned long> bits(KEY_MAX / (sizeof(long) * CHAR_BIT) + 1);
        if (ioctl(fd, EVIOCGBIT(EV_KEY, bits.size() * sizeof(long)), bits.data()) < 0) {
            return false;
        }
        return bits[key / (sizeof(long) * CHAR_BIT)] & (1UL << (key % (sizeof(long) * CHAR_BIT)));
    }

    void run()
    {
        pollfd fds { m_fd, POLLIN, 0 };
        while (!m_stop) {
            if (poll(&fds, 1, 200) <= 0) {
                continue;
            }
            input_event events[64];
            const ssize_t n = ::read(m_fd, events, sizeof events);
            for (ssize_t i = 0; i < n / ssize_t(sizeof(input_event)); i++) {
                if (events[i].type != EV_KEY) {
                    continue;
                }
                if (events[i].code == BTN_TOOL_RUBBER) {
                    m_eraser = events[i].value != 0;
                } else if (events[i].code == BTN_TOOL_PEN && events[i].value) {
                    m_eraser = false;
                }
            }
        }
    }

    int m_fd = -1;
    std::thread m_thread;
    std::atomic<bool> m_stop { false };
    std::atomic<bool> m_eraser { false };
};
