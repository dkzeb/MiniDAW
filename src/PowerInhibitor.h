#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#if JUCE_LINUX
#include <fcntl.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

inline juce::Rectangle<int> clampWindowBoundsToArea(juce::Rectangle<int> bounds, juce::Rectangle<int> area) {
    if (area.isEmpty()) return bounds;
    const int w = juce::jmin(bounds.getWidth(), area.getWidth());
    const int h = juce::jmin(bounds.getHeight(), area.getHeight());
    const int x = juce::jlimit(area.getX(), juce::jmax(area.getX(), area.getRight() - w), bounds.getX());
    const int y = juce::jlimit(area.getY(), juce::jmax(area.getY(), area.getBottom() - h), bounds.getY());
    return { x, y, w, h };
}

class PowerInhibitor {
public:
    PowerInhibitor() = default;
    ~PowerInhibitor() { setActive(false); }

    PowerInhibitor(const PowerInhibitor&) = delete;
    PowerInhibitor& operator=(const PowerInhibitor&) = delete;

    bool isActive() const noexcept { return active; }

    void setActive(bool shouldInhibit) {
        if (active == shouldInhibit) return;
        active = shouldInhibit;
        juce::Desktop::getInstance().setScreenSaverEnabled(!active);
       #if JUCE_LINUX
        if (active) startLinuxInhibit();
        else stopLinuxInhibit();
       #endif
    }

private:
    bool active = false;

   #if JUCE_LINUX
    pid_t childPid = -1;
    int pipeWriteFd = -1;

    void startLinuxInhibit() {
        stopLinuxInhibit();
        int fds[2] { -1, -1 };
        if (::pipe2(fds, O_CLOEXEC) != 0) return;

        const pid_t pid = ::fork();
        if (pid < 0) {
            ::close(fds[0]);
            ::close(fds[1]);
            return;
        }
        if (pid == 0) {
            ::dup2(fds[0], STDIN_FILENO);
            ::close(fds[0]);
            ::close(fds[1]);
            const int devNull = ::open("/dev/null", O_WRONLY);
            if (devNull >= 0) {
                ::dup2(devNull, STDOUT_FILENO);
                ::dup2(devNull, STDERR_FILENO);
                ::close(devNull);
            }
            const char* argv[] {
                "systemd-inhibit",
                "--what=idle:sleep",
                "--who=MiniDAW",
                "--why=MiniDAW fullscreen mode",
                "--mode=block",
                "cat",
                nullptr
            };
            ::execvp("systemd-inhibit", const_cast<char* const*>(argv));
            ::_exit(127);
        }

        ::close(fds[0]);
        pipeWriteFd = fds[1];
        childPid = pid;
    }

    void stopLinuxInhibit() {
        if (pipeWriteFd >= 0) {
            ::close(pipeWriteFd);
            pipeWriteFd = -1;
        }
        if (childPid > 0) {
            ::kill(childPid, SIGTERM);
            int status = 0;
            while (::waitpid(childPid, &status, 0) < 0 && errno == EINTR) {}
            childPid = -1;
        }
    }
   #endif
};
