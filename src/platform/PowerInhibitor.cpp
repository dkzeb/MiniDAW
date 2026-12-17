#include "platform/PowerInhibitor.h"

#if JUCE_LINUX
#include <cerrno>
#include <fcntl.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace minidaw {

PowerInhibitor::~PowerInhibitor() {
    setActive(false);
}

void PowerInhibitor::setActive(bool shouldInhibit) {
    if (active == shouldInhibit) return;
    active = shouldInhibit;
    juce::Desktop::getInstance().setScreenSaverEnabled(!active);
   #if JUCE_LINUX
    if (active) startLinuxInhibit();
    else stopLinuxInhibit();
   #endif
}

#if JUCE_LINUX
void PowerInhibitor::startLinuxInhibit() {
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

void PowerInhibitor::stopLinuxInhibit() {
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

} // namespace minidaw
