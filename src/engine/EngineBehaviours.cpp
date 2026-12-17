#include "engine/EngineBehaviours.h"

#include <iostream>

namespace minidaw {

MiniDAWProperties::MiniDAWProperties()
    : te::PropertyStorage("MiniDAW Playlist") {}

juce::File MiniDAWProperties::getAppPrefsFolder() {
    auto overrideDir = juce::SystemStats::getEnvironmentVariable("MINIDAW_STATE_DIR", {});
    if (overrideDir.isEmpty()) return te::PropertyStorage::getAppPrefsFolder();
    juce::File folder(overrideDir);
    folder.createDirectory();
    return folder;
}

juce::String MiniDAWProperties::getApplicationVersion() {
    return MINIDAW_VERSION;
}

DeviceBehaviour::DeviceBehaviour(bool noDevices)
    : offline(noDevices) {}

bool DeviceBehaviour::autoInitialiseDeviceManager() {
    return false;
}

int DeviceBehaviour::getNumberOfCPUsToUseForAudio() {
    return juce::jmin(2, juce::SystemStats::getNumCpus());
}

NativeUIBehaviour::NativeUIBehaviour(bool headless)
    : offline(headless) {}

void NativeUIBehaviour::runTaskWithProgressBar(te::ThreadPoolJobWithProgress& task) {
    struct Progress : juce::ThreadWithProgressWindow {
        te::ThreadPoolJobWithProgress& job;
        explicit Progress(te::ThreadPoolJobWithProgress& j)
            : juce::ThreadWithProgressWindow(j.getJobName(), true, false), job(j) {}
        void run() override {
            while (job.runJob() != juce::ThreadPoolJob::jobHasFinished)
                setProgress(job.getCurrentTaskProgress());
        }
    };
    struct Runner : juce::Thread {
        te::ThreadPoolJobWithProgress& job;
        explicit Runner(te::ThreadPoolJobWithProgress& j)
            : juce::Thread(j.getJobName()), job(j) {
            startThread();
        }
        ~Runner() override {
            job.signalJobShouldExit();
            waitForThreadToExit(10000);
        }
        void run() override {
            while (!threadShouldExit() && job.runJob() != juce::ThreadPoolJob::jobHasFinished) {}
        }
    };

    if (offline) {
        Runner runner(task);
        while (runner.isThreadRunning())
            juce::MessageManager::getInstance()->runDispatchLoopUntil(10);
    } else {
        Progress progress(task);
        progress.runThread();
    }
}

void NativeUIBehaviour::showWarningMessage(const juce::String& text) {
    std::cerr << "Engine warning: " << text << std::endl;
    if (!offline)
        juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "MiniDAW", text);
}

} // namespace minidaw
