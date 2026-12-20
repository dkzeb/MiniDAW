#include "app/Workstation.h"
#include "engine/Session.h"
#include "mcp/McpServer.h"
#include "platform/PluginScanner.h"
#include "testing/SelfTestRunner.h"
#include "ui/theme/Theme.h"

#include <JuceHeader.h>
#include <tracktion_engine/tracktion_engine.h>
#include <ctime>
#include <iostream>
#include <memory>

namespace minidaw {

using namespace juce;

class MiniDAWApplication : public JUCEApplication {
    Theme theme;

    class MainWindow : public DocumentWindow {
    public:
        explicit MainWindow(File initial = {})
            : DocumentWindow("MiniDAW", Palette::bg, allButtons, false) {
            setUsingNativeTitleBar(true);
            setContentOwned(new Workstation(initial), true);
            setResizable(true, false);
            setResizeLimits(940, 580, 4000, 2400);
            if (auto* display = Desktop::getInstance().getDisplays().getPrimaryDisplay()) {
                auto area = display->userBounds.getLargestIntegerWithin();
                const int width = jlimit(940, 1280, area.getWidth() - 28);
                const int height = jlimit(580, 840, area.getHeight() - 48);
                setBounds(area.getCentreX() - width / 2, area.getCentreY() - height / 2, width, height);
            }
            addToDesktop();
            setVisible(true);
        }

        void closeButtonPressed() override {
            JUCEApplication::getInstance()->systemRequestedQuit();
        }
    };

    std::unique_ptr<MainWindow> window;
    std::unique_ptr<McpTcpBridge> mcpBridge;

public:
    const String getApplicationName() override { return "MiniDAW"; }
    const String getApplicationVersion() override { return MINIDAW_VERSION; }
    bool moreThanOneInstanceAllowed() override { return true; }

    void initialise(const String& commandLine) override {
        {
            int childExit = 0;
            if (OutOfProcessPluginScanner::runChildScanIfRequested(commandLine, childExit)) {
                setApplicationReturnValue(childExit);
                quit();
                return;
            }
        }
        if (te::PluginManager::startChildProcessPluginScan(commandLine)) return;
        LookAndFeel::setDefaultLookAndFeel(&theme);

        if (commandLine.startsWith("--mcp-connect") || commandLine.startsWith("--mcp --connect")) {
            const String rest = commandLine.fromFirstOccurrenceOf("connect", false, false).trim();
            const int port = rest.isNotEmpty() ? rest.getIntValue() : 7849;
            setApplicationReturnValue(McpServer::runStdioProxy(port > 0 ? port : 7849));
            quit();
            return;
        }

        if (commandLine.startsWith("--mcp") && !commandLine.startsWith("--mcp-port")) {
            const String projArg = commandLine.fromFirstOccurrenceOf("--mcp", false, false).trim().unquoted();
            {
                Session session(true);
                if (projArg.isNotEmpty()) {
                    const File f(projArg);
                    if (f.existsAsFile())
                        session.open(f);
                }
                McpServer server(session);
                setApplicationReturnValue(server.runStdio());
            }
            quit();
            return;
        }

        if (commandLine.startsWith("--self-test")) {
            auto folder = File(commandLine.fromFirstOccurrenceOf("--self-test", false, false).trim().unquoted());
            {
                Session session(true);
                setApplicationReturnValue(SelfTestRunner::runAll(session, folder) ? 0 : 1);
            }
            quit();
            return;
        }

        if (commandLine.startsWith("--benchmark")) {
            auto folder = File(commandLine.fromFirstOccurrenceOf("--benchmark", false, false).trim().unquoted());
            folder.createDirectory();
            auto started = Time::getMillisecondCounterHiRes();
            window = std::make_unique<MainWindow>(folder.getChildFile("Idle.tracktionedit"));
            auto startup = Time::getMillisecondCounterHiRes() - started;
            Timer::callAfterDelay(5000, [this, folder, startup] {
                auto cpu = std::clock();
                auto wall = Time::getMillisecondCounterHiRes();
                Timer::callAfterDelay(60000, [this, folder, startup, cpu, wall] {
                    auto elapsed = (Time::getMillisecondCounterHiRes() - wall) / 1000;
                    auto percent = 100.0 * (std::clock() - cpu) / CLOCKS_PER_SEC / elapsed;
                    auto* app = dynamic_cast<Workstation*>(window->getContentComponent());
                    auto* device = app->s.engine.getDeviceManager().deviceManager.getCurrentAudioDevice();
                    String deviceReport = device
                        ? "Device: " + device->getTypeName() + " / " + device->getName()
                              + "\nSample rate: " + String(device->getCurrentSampleRate())
                              + "\nBuffer: " + String(device->getCurrentBufferSizeSamples())
                              + "\nActive output channels: " + String(device->getActiveOutputChannels().countNumberOfSetBits()) + "\n"
                        : "No audio device opened\n";
                    String report = deviceReport
                        + "MiniDAW empty-project benchmark\nStartup to window: " + String(startup, 1)
                        + " ms\nIdle measurement: " + String(elapsed, 2)
                        + " seconds\nCPU percent of one logical core: " + String(percent, 3) + "\n";
                    StringArray lines;
                    lines.addLines(File("/proc/self/status").loadFileAsString());
                    for (auto& line : lines)
                        if (line.startsWith("VmRSS:") || line.startsWith("VmHWM:"))
                            report += line + "\n";
                    folder.getChildFile("benchmark.txt").replaceWithText(report);
                    std::cout << report << std::flush;
                    quit();
                });
            });
        } else if (commandLine.startsWith("--ui-smoke")) {
            auto folder = File(commandLine.fromFirstOccurrenceOf("--ui-smoke", false, false).trim().unquoted());
            auto project = folder.getChildFile("Playlist.tracktionedit");
            if (!project.existsAsFile()) project = folder.getChildFile("Composition.tracktionedit");
            window = std::make_unique<MainWindow>(project);
            Timer::callAfterDelay(1000, [this, folder] {
                if (auto* ws = dynamic_cast<Workstation*>(window->getContentComponent()))
                    ws->captureSmoke(folder);
            });
        } else {
            window = std::make_unique<MainWindow>();

            int mcpPort = 0;
            if (commandLine.contains("--mcp-port")) {
                mcpPort = commandLine.fromFirstOccurrenceOf("--mcp-port", false, false).trim().getIntValue();
            } else {
                const String envPort = SystemStats::getEnvironmentVariable("MINIDAW_MCP_PORT", {});
                if (envPort.isNotEmpty())
                    mcpPort = envPort.getIntValue();
            }
            if (mcpPort > 0) {
                if (auto* ws = dynamic_cast<Workstation*>(window->getContentComponent())) {
                    mcpBridge = std::make_unique<McpTcpBridge>(ws->s, mcpPort, [ws] { ws->refresh(); });
                    mcpBridge->start();
                }
            }
        }
    }

    void shutdown() override {
        mcpBridge.reset();
        window.reset();
        LookAndFeel::setDefaultLookAndFeel(nullptr);
    }

    void systemRequestedQuit() override {
        quit();
    }
};

} // namespace minidaw

START_JUCE_APPLICATION(minidaw::MiniDAWApplication)
