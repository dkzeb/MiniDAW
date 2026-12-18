#include "platform/PluginScanner.h"

namespace minidaw {

using namespace juce;

OutOfProcessPluginScanner::OutOfProcessPluginScanner(int timeoutMs)
    : timeoutMillis(jmax(1000, timeoutMs)) {}

bool OutOfProcessPluginScanner::findPluginTypesFor(AudioPluginFormat& format,
                                                   OwnedArray<PluginDescription>& result,
                                                   const String& fileOrIdentifier) {
    if (shouldExit()) return false;

    const auto exe = File::getSpecialLocation(File::currentExecutableFile);
    if (!exe.existsAsFile()) return false;

    const auto outFile = File::getSpecialLocation(File::tempDirectory)
        .getChildFile("minidaw-scan-" + Uuid().toString() + ".xml");
    outFile.deleteFile();

    StringArray args;
    args.add(exe.getFullPathName());
    args.add("--scan-plugin-file");
    args.add(format.getName());
    args.add(fileOrIdentifier);
    args.add(outFile.getFullPathName());

    activeChild = std::make_unique<ChildProcess>();
    if (!activeChild->start(args, 0)) {
        activeChild.reset();
        return false;
    }

    const double deadline = Time::getMillisecondCounterHiRes() + (double)timeoutMillis;
    while (activeChild->isRunning()) {
        if (shouldExit() || Time::getMillisecondCounterHiRes() > deadline) {
            activeChild->kill();
            activeChild.reset();
            outFile.deleteFile();
            return false;
        }
        Thread::sleep(25);
    }

    const int exitCode = activeChild->getExitCode();
    activeChild.reset();
    if (exitCode != 0 || !outFile.existsAsFile()) {
        outFile.deleteFile();
        return false;
    }

    auto xml = parseXML(outFile);
    outFile.deleteFile();
    if (!xml || !xml->hasTagName("PLUGINS"))
        return false;

    for (auto* child : xml->getChildIterator()) {
        auto desc = std::make_unique<PluginDescription>();
        if (desc->loadFromXml(*child))
            result.add(desc.release());
    }
    return true;
}

void OutOfProcessPluginScanner::scanFinished() {
    if (activeChild) {
        if (activeChild->isRunning()) activeChild->kill();
        activeChild.reset();
    }
}

bool OutOfProcessPluginScanner::runChildScanIfRequested(const String& commandLine, int& outExitCode) {
    StringArray tokens;
    tokens.addTokens(commandLine, true);
    for (auto& t : tokens) t = t.unquoted();

    const int flagIdx = tokens.indexOf("--scan-plugin-file");
    if (flagIdx < 0) return false;

    outExitCode = 1;
    if (flagIdx + 3 >= tokens.size()) return true;

    const String formatName = tokens[flagIdx + 1];
    const String identifier = tokens[flagIdx + 2];
    const File outFile(tokens[flagIdx + 3]);

    AudioPluginFormatManager fm;
   #if JUCE_PLUGINHOST_VST3
    fm.addFormat(std::make_unique<VST3PluginFormat>());
   #endif
   #if JUCE_PLUGINHOST_LV2
    fm.addFormat(std::make_unique<LV2PluginFormat>());
   #endif

    AudioPluginFormat* targetFormat = nullptr;
    for (int i = 0; i < fm.getNumFormats(); ++i) {
        if (fm.getFormat(i)->getName().equalsIgnoreCase(formatName)) {
            targetFormat = fm.getFormat(i);
            break;
        }
    }
    if (!targetFormat) return true;

    OwnedArray<PluginDescription> found;
    targetFormat->findAllTypesForFile(found, identifier);

    XmlElement root("PLUGINS");
    for (auto* d : found)
        if (auto xml = d->createXml())
            root.addChildElement(xml.release());

    if (root.writeTo(outFile))
        outExitCode = 0;
    return true;
}

} // namespace minidaw
