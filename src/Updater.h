#pragma once
#include <JuceHeader.h>
#include <array>

class Updater : private juce::Thread {
public:
    struct Result {
        bool ok = false;
        bool updateAvailable = false;
        juce::String latestTag;
        juce::String currentVersion;
    };

    Updater() : juce::Thread("MiniDAW Update Check") {}

    ~Updater() override {
        signalThreadShouldExit();
        stopThread(2000);
    }

    static std::array<int, 3> parseSemver(const juce::String& raw) {
        auto clean = raw.trim();
        if (clean.startsWithIgnoreCase("v")) clean = clean.substring(1);
        auto dash = clean.indexOfChar('-');
        if (dash >= 0) clean = clean.substring(0, dash);
        auto parts = juce::StringArray::fromTokens(clean, ".", "");
        return {
            parts.size() > 0 ? parts[0].getIntValue() : 0,
            parts.size() > 1 ? parts[1].getIntValue() : 0,
            parts.size() > 2 ? parts[2].getIntValue() : 0
        };
    }

    static bool isNewerVersion(const juce::String& latest, const juce::String& current) {
        return parseSemver(latest) > parseSemver(current);
    }

    void checkAsync(const juce::String& currentVersion, std::function<void(Result)> onDone) {
        if (isThreadRunning()) return;
        currentVer = currentVersion;
        callback = std::move(onDone);
        startThread();
    }

    static void launchUpdate(const juce::String& tag, std::function<void(const juce::String&)> statusMessage) {
       #if JUCE_LINUX
        juce::String cmd = "minidaw-update";
        if (!juce::File("/usr/bin/minidaw-update").existsAsFile()) {
            auto sibling = juce::File::getSpecialLocation(juce::File::currentExecutableFile).getSiblingFile("minidaw-update");
            if (sibling.existsAsFile()) cmd = sibling.getFullPathName();
        }
        const char* terms[] {"konsole", "alacritty", "kitty", "wezterm", "xfce4-terminal", "gnome-terminal", "xterm"};
        for (const char* term : terms) {
            juce::ChildProcess probe;
            if (probe.start(juce::StringArray{"which", term}) && probe.waitForProcessToFinish(1000) && probe.getExitCode() == 0) {
                juce::String shellCmd = cmd + " --version " + tag + "; echo; read -r -p 'Press Enter to close...' _";
                juce::ChildProcess launcher;
                juce::StringArray args;
                if (juce::String(term) == "gnome-terminal")
                    args = {term, "--", "bash", "-lc", shellCmd};
                else if (juce::String(term) == "wezterm")
                    args = {term, "start", "--", "bash", "-lc", shellCmd};
                else
                    args = {term, "-e", "bash", "-lc", shellCmd};
                if (launcher.start(args)) {
                    if (statusMessage) statusMessage("Updater launched in " + juce::String(term));
                    return;
                }
            }
        }
        juce::SystemClipboard::copyTextToClipboard(cmd);
        juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::InfoIcon, "Update MiniDAW",
            "Run this command in your terminal (copied to clipboard):\n\n" + cmd);
       #elif JUCE_WINDOWS
        auto ver = tag.startsWithIgnoreCase("v") ? tag.substring(1) : tag;
        auto installRoot = juce::File::getSpecialLocation(juce::File::currentExecutableFile)
                               .getParentDirectory().getParentDirectory();
        auto tempDir = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("minidaw-update");
        tempDir.createDirectory();
        auto script = tempDir.getChildFile("update.ps1");
        auto pid = juce::String((int)juce::SystemStats::getCurrentProcessId());
        auto zipName = "MiniDAW-" + ver + "-windows-x64.zip";
        juce::String ps;
        ps << "$ErrorActionPreference = 'Stop'\n"
           << "$tmp = '" << tempDir.getFullPathName().replace("'", "''") << "'\n"
           << "$dest = '" << installRoot.getFullPathName().replace("'", "''") << "'\n"
           << "$base = 'https://github.com/dkzeb/MiniDAW/releases/download/" << tag << "'\n"
           << "$zip = Join-Path $tmp '" << zipName << "'\n"
           << "$sums = Join-Path $tmp 'SHA256SUMS.windows.txt'\n"
           << "Invoke-WebRequest -Uri \"$base/SHA256SUMS.windows.txt\" -OutFile $sums\n"
           << "Invoke-WebRequest -Uri \"$base/" << zipName << "\" -OutFile $zip\n"
           << "$expected = ((Get-Content $sums | Select-String '" << zipName << "').ToString().Split(' ', [System.StringSplitOptions]::RemoveEmptyEntries)[0]).ToLower()\n"
           << "$actual = (Get-FileHash $zip -Algorithm SHA256).Hash.ToLower()\n"
           << "if ($expected -ne $actual) { throw 'SHA256 mismatch' }\n"
           << "$stage = Join-Path $tmp 'stage'\n"
           << "if (Test-Path $stage) { Remove-Item $stage -Recurse -Force }\n"
           << "Expand-Archive -Path $zip -DestinationPath $stage -Force\n"
           << "Wait-Process -Id " << pid << " -ErrorAction SilentlyContinue\n"
           << "Copy-Item -Path \"$stage\\*\" -Destination $dest -Recurse -Force\n"
           << "Start-Process (Join-Path $dest 'bin\\MiniDAW.exe')\n";
        script.replaceWithText(ps);
        juce::ChildProcess proc;
        if (proc.start(juce::StringArray{"powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", script.getFullPathName()})) {
            if (statusMessage) statusMessage("Downloading update and restarting...");
            juce::JUCEApplication::getInstance()->systemRequestedQuit();
            return;
        }
        juce::URL("https://github.com/dkzeb/MiniDAW/releases/tag/" + tag).launchInDefaultBrowser();
       #else
        juce::ignoreUnused(statusMessage);
        juce::URL("https://github.com/dkzeb/MiniDAW/releases/tag/" + tag).launchInDefaultBrowser();
       #endif
    }

private:
    juce::String currentVer;
    std::function<void(Result)> callback;

    void run() override {
        Result res;
        res.currentVersion = currentVer;
        juce::String tag = fetchLatestTag();
        if (tag.isNotEmpty()) {
            res.ok = true;
            res.latestTag = tag;
            res.updateAvailable = isNewerVersion(tag, currentVer);
        }
        auto cb = callback;
        juce::MessageManager::callAsync([cb, res] {
            if (cb) cb(res);
        });
    }

    juce::String fetchLatestTag() {
        juce::ChildProcess proc;
       #if JUCE_WINDOWS
        const juce::StringArray cmd {
            "powershell", "-NoProfile", "-NonInteractive", "-Command",
            "(Invoke-RestMethod -TimeoutSec 6 'https://api.github.com/repos/dkzeb/MiniDAW/releases/latest').tag_name"
        };
        if (proc.start(cmd) && proc.waitForProcessToFinish(8000) && proc.getExitCode() == 0)
            return proc.readAllProcessOutput().trim();
       #else
        if (proc.start(juce::StringArray{"curl", "-fsSL", "--max-time", "6",
                                         "https://api.github.com/repos/dkzeb/MiniDAW/releases/latest"})) {
            if (proc.waitForProcessToFinish(8000) && proc.getExitCode() == 0) {
                auto json = proc.readAllProcessOutput();
                auto parsed = juce::JSON::parse(json);
                if (auto* obj = parsed.getDynamicObject())
                    return obj->getProperty("tag_name").toString().trim();
            }
        }
        juce::ChildProcess ghProc;
        if (ghProc.start(juce::StringArray{"gh", "release", "view", "--repo", "dkzeb/MiniDAW", "--json", "tagName", "-q", ".tagName"})) {
            if (ghProc.waitForProcessToFinish(8000) && ghProc.getExitCode() == 0)
                return ghProc.readAllProcessOutput().trim();
        }
       #endif
        return {};
    }
};
