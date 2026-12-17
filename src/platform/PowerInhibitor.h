#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#if JUCE_LINUX
#include <sys/types.h>
#endif

namespace minidaw {

class IPowerInhibitor {
public:
    virtual ~IPowerInhibitor() = default;
    virtual bool isActive() const noexcept = 0;
    virtual void setActive(bool shouldInhibit) = 0;
};

class PowerInhibitor final : public IPowerInhibitor {
public:
    PowerInhibitor() = default;
    ~PowerInhibitor() override;

    PowerInhibitor(const PowerInhibitor&) = delete;
    PowerInhibitor& operator=(const PowerInhibitor&) = delete;

    bool isActive() const noexcept override { return active; }
    void setActive(bool shouldInhibit) override;

private:
    bool active = false;

   #if JUCE_LINUX
    pid_t childPid = -1;
    int pipeWriteFd = -1;

    void startLinuxInhibit();
    void stopLinuxInhibit();
   #endif
};

} // namespace minidaw
