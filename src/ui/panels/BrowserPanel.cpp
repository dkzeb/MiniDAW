#include "ui/panels/BrowserPanel.h"
#include "engine/Session.h"
#include "ui/theme/Theme.h"

namespace minidaw {

using namespace juce;

bool BrowserPanel::isPreset(const File& file) {
    return file.hasFileExtension("minidawpreset;trkpreset");
}

File BrowserPanel::library() const {
    return File::getSpecialLocation(File::userDocumentsDirectory).getChildFile("MiniDAW Sounds");
}

File BrowserPanel::presetFolder() const {
    return library().getChildFile("Presets");
}

File BrowserPanel::selectedFile() const {
    int row = list.getSelectedRow();
    return isPositiveAndBelow(row, (int)rows.size()) ? rows[(size_t)row].file : File();
}

void BrowserPanel::toggleFavourite(File file) {
    auto path = file.getFullPathName();
    if (favourites.contains(path)) favourites.removeString(path);
    else favourites.add(path);
    Array<var> values;
    for (auto& value : favourites) values.add(value);
    s.engine.getPropertyStorage().getPropertiesFile().setValue("browserFavourites", JSON::toString(var(values), true));
    rebuild();
}

void BrowserPanel::audition() {
    const auto file = selectedFile();
    const bool same = preview && previewFile == file;
    stopPreview();
    if (same || !file.existsAsFile() || (isPreset(file) || file.hasFileExtension("mid;midi"))) return;
    auto& current = s.edit->getTransport();
    if (current.isPlaying() || current.isRecording()) {
        previewStatus = "Stop the project to preview";
        repaint();
        return;
    }
    if (!s.engine.getDeviceManager().deviceManager.getCurrentAudioDevice()) {
        previewStatus = "No audio device";
        repaint();
        return;
    }
    if (te::AudioFile(s.engine, file).getLength() <= 0.0) {
        previewStatus = "Unable to open audio";
        repaint();
        return;
    }
    bool matched = false;
    preview = te::Edit::createEditForPreviewingFile(s.engine, file, s.edit.get(), previewTempoSync, false, &matched, {});
    if (!preview || preview->getLength().inSeconds() <= 0.0) {
        stopPreview();
        previewStatus = "Unable to preview this file";
        repaint();
        return;
    }
    previewFile = file;
    if (auto volume = preview->getMasterVolumePlugin()) volume->setVolumeDb(-12.0f);
    previewStatus = matched ? "Preview - tempo matched" : "Preview - original tempo";
    preview->getTransport().play(false);
    startTimer(100);
    repaint();
}

void BrowserPanel::timerCallback() {
    auto& transport = preview->getTransport();
    if (!transport.isPlaying() || transport.getPosition().inSeconds() >= preview->getLength().inSeconds())
        stopPreview();
}

Rectangle<int> BrowserPanel::tabRect(int i) const {
    int w = (getWidth() - 24) / 3;
    return { 12 + i * w, 32, w, 26 };
}

Rectangle<int> BrowserPanel::previewPlayRect() const {
    return { 14, getHeight() - 38, 24, 24 };
}

Rectangle<int> BrowserPanel::previewAddRect() const {
    return { getWidth() - 40, getHeight() - 38, 26, 24 };
}

void BrowserPanel::addGroup(const String& id, const String& name, bool backlog, std::vector<Row>& children) {
    if (children.empty() && !backlog) return;
    bool exp = !collapsed.count(id);
    rows.push_back({ true, exp, backlog, 0, id, name, {}, {}, {}, {} });
    if (exp) for (auto& c : children) rows.push_back(std::move(c));
}

void BrowserPanel::rebuild() {
    rows.clear();
    auto q = search.getText().trim().toLowerCase();
    auto match = [&](const String& t) { return q.isEmpty() || t.toLowerCase().contains(q); };
    if (activeTab == 0) {
        std::vector<Row> builtin, inst, fx;
        if (match("4osc synth")) builtin.push_back({ false, true, false, 1, {}, "4OSC Synth", "Built-in", te::FourOscPlugin::xmlTypeName, {}, {} });
        if (match("sampler")) builtin.push_back({ false, true, false, 1, {}, "Sampler", "Built-in", te::SamplerPlugin::xmlTypeName, {}, {} });
        for (auto& d : s.engine.getPluginManager().knownPluginList.getTypes()) {
            if (!match(d.name + " " + d.pluginFormatName)) continue;
            Row r { false, true, false, 1, {}, d.name, d.pluginFormatName, te::ExternalPlugin::xmlTypeName, d, {} };
            if (d.isInstrument) inst.push_back(std::move(r));
            else fx.push_back(std::move(r));
        }
        addGroup("builtin", "Built-in", false, builtin);
        addGroup("inst", "Instruments", false, inst);
        addGroup("fx", "Effects", false, fx);
    } else if (activeTab == 1) {
        auto scan = [&](const File& dir, const String& gid, const String& gname) {
            if (!dir.isDirectory()) return;
            std::vector<Row> items;
            for (auto& f : dir.findChildFiles(File::findFiles, true, "*.wav;*.flac;*.aif;*.aiff;*.ogg;*.mp3;*.mid;*.midi"))
                if (match(f.getFileName()))
                    items.push_back({ false, true, false, 1, {}, f.getFileNameWithoutExtension(), f.getFileExtension().toUpperCase(), {}, {}, f });
            addGroup(gid, gname, false, items);
        };
        if (s.file != File()) scan(s.file.getSiblingFile("Media"), "media", "Project Media");
        scan(File::getSpecialLocation(File::userDocumentsDirectory).getChildFile("MiniDAW Playlist Projects"), "proj", "User Library");
    } else {
        auto addFiles = [&](const String& group, const String& heading, const Array<File>& files) {
            std::vector<Row> children;
            for (auto& f : files)
                if (f.existsAsFile() && match(heading + " " + f.getFileName()))
                    children.push_back({ false, true, false, 1, {}, f.getFileNameWithoutExtension(), f.getFileExtension().toUpperCase(), {}, {}, f });
            addGroup(group, heading, false, children);
        };
        Array<File> favouriteFiles;
        for (auto& path : favourites) favouriteFiles.add(File(path));
        addFiles("favourites", "Favorites", favouriteFiles);
        auto root = library();
        addFiles("library", "Local sounds", root.findChildFiles(File::findFiles, false, audioFiles));
        auto factory = File::getSpecialLocation(File::currentExecutableFile).getParentDirectory()
            .getChildFile("../share/minidaw/Sounds");
        if (!factory.isDirectory()) factory = File(MINIDAW_BUILD_SOUNDS);
        for (auto category : factory.findChildFiles(File::findDirectories, false))
            addFiles(category.getFullPathName(), "Factory " + category.getFileName(),
                category.findChildFiles(File::findFiles, false, category.getFileName() == "Presets" ? "*.minidawpreset" : audioFiles));
        auto presets = root.getChildFile("Presets");
        addFiles("presets", "Presets", presets.findChildFiles(File::findFiles, false, "*.minidawpreset;*.trkpreset"));
        for (auto folder : presets.findChildFiles(File::findDirectories, false))
            addFiles(folder.getFullPathName(), folder.getFileName(), folder.findChildFiles(File::findFiles, true, "*.minidawpreset;*.trkpreset"));
        for (auto* category : { "Drums", "Bass", "Synths", "Keys", "Guitar", "Orchestral", "Vocals", "FX", "Loops" }) {
            auto dir = root.getChildFile(category);
            addFiles(category, category, dir.findChildFiles(File::findFiles, true, audioFiles));
        }
    }
    list.updateContent();
    repaint();
}

void BrowserPanel::triggerRow(int idx) {
    if (idx < 0 || idx >= (int)rows.size()) return;
    auto& r = rows[(size_t)idx];
    if (r.isGroup) {
        if (collapsed.count(r.id)) collapsed.erase(r.id);
        else collapsed.insert(r.id);
        rebuild();
        return;
    }
    if (r.backlog) return;
    if (activeTab == 0 && onAddPlugin) onAddPlugin(r.typeId, r.desc);
    else if (r.file.existsAsFile()) {
        if (isPreset(r.file) && onPreset) onPreset(r.file);
        else if (onImportFile) onImportFile(r.file);
    }
}

void BrowserPanel::stopPreview() {
    stopTimer();
    if (preview) preview->getTransport().stop(false, false);
    preview.reset();
    previewFile = File();
    previewStatus = "Select an audio file to preview";
    repaint();
}

BrowserPanel::BrowserPanel(Session& session) : s(session) {
    auto stored = JSON::parse(s.engine.getPropertyStorage().getPropertiesFile().getValue("browserFavourites"));
    if (auto* paths = stored.getArray())
        for (auto& path : *paths) favourites.add(path.toString());
    addAndMakeVisible(dockButton);
    addAndMakeVisible(hideButton);
    dockButton.setTooltip("Dock browser on Left / Right side");
    hideButton.setTooltip("Hide browser panel");
    dockButton.onClick = [this] { if (onToggleDock) onToggleDock(); };
    hideButton.onClick = [this] { if (onHide) onHide(); };

    addAndMakeVisible(search);
    search.setTextToShowWhenEmpty("Search sounds, presets, etc.", Palette::ink.withAlpha(.38f));
    search.setIndents(24, 4);
    search.onTextChange = [this] { rebuild(); };

    addAndMakeVisible(list);
    list.setColour(ListBox::backgroundColourId, Colour(0xff12191e));
    list.setRowHeight(24);
    refresh();
}

BrowserPanel::~BrowserPanel() {
    stopPreview();
}

void BrowserPanel::refresh() {
    dockButton.setButtonText(dockRight ? "<- L" : "R ->");
    rebuild();
}

void BrowserPanel::setActiveTab(int tab) {
    const int next = jlimit(0, 2, tab);
    if (next == activeTab) return;
    stopPreview();
    activeTab = next;
    rebuild();
    if (!rows.empty()) list.selectRow(0);
    repaint();
}

void BrowserPanel::selectRowByIndex(int idx) {
    if (rows.empty()) return;
    const int clamped = jlimit(0, (int)rows.size() - 1, idx);
    list.selectRow(clamped);
    list.scrollToEnsureRowIsOnscreen(clamped);
}

void BrowserPanel::activateSelectedRow() {
    const int row = list.getSelectedRow();
    if (isPositiveAndBelow(row, (int)rows.size()))
        triggerRow(row);
    else if (!rows.empty()) {
        list.selectRow(0);
        triggerRow(0);
    }
}

void BrowserPanel::auditionSelectedRow() {
    audition();
}

std::vector<BrowserPanel::HardwareRow> BrowserPanel::rowsWindow(int centerRow, int maxCount, int& outStartIndex) const {
    std::vector<HardwareRow> out;
    const int n = (int)rows.size();
    if (n <= 0 || maxCount <= 0) { outStartIndex = 0; return out; }
    const int clampedCenter = jlimit(0, n - 1, centerRow < 0 ? 0 : centerRow);
    int start = jmax(0, clampedCenter - maxCount / 2);
    if (start + maxCount > n) start = jmax(0, n - maxCount);
    outStartIndex = start;
    const int end = jmin(n, start + maxCount);
    out.reserve((size_t)(end - start));
    for (int i = start; i < end; ++i) {
        const auto& r = rows[(size_t)i];
        out.push_back({ r.label, r.sub, r.isGroup, r.expanded, r.indent });
    }
    return out;
}

int BrowserPanel::getNumRows() {
    return (int)rows.size();
}

void BrowserPanel::selectedRowsChanged(int) {
    stopPreview();
}

void BrowserPanel::paintListBoxItem(int row, Graphics& g, int w, int h, bool selected) {
    if (row < 0 || row >= (int)rows.size()) return;
    auto& r = rows[(size_t)row];
    g.fillAll(selected ? Palette::raised.brighter(.14f) : Colour(0xff12191e));
    int x = 8 + r.indent * 14;
    if (r.isGroup) {
        Path p;
        if (r.expanded) p.addTriangle((float)x, h * .5f - 2.0f, (float)x + 7.0f, h * .5f - 2.0f, (float)x + 3.5f, h * .5f + 3.0f);
        else p.addTriangle((float)x + 1.0f, h * .5f - 3.5f, (float)x + 1.0f, h * .5f + 3.5f, (float)x + 6.0f, h * .5f);
        g.setColour(Palette::ink.withAlpha(.55f));
        g.fillPath(p);
        g.setColour(Palette::ink.withAlpha(.85f));
        g.drawRoundedRectangle((float)x + 12.0f, h * .5f - 4.5f, 10.0f, 8.0f, 1.5f, 1.2f);
        g.setFont(FontOptions(12.0f, Font::bold));
        g.setColour(Palette::ink);
        g.drawText(r.label, x + 27, 0, w - x - 32, h, Justification::centredLeft);
    } else {
        g.setColour(selected ? Palette::accent : Palette::ink.withAlpha(.45f));
        g.fillRoundedRectangle((float)x + 2.0f, h * .5f - 3.5f, 7.0f, 7.0f, 2.0f);
        g.setFont(12.0f);
        g.setColour(selected ? Palette::accent : Palette::ink.withAlpha(.9f));
        g.drawText(r.label, x + 14, 0, w - x - 68, h, Justification::centredLeft);
        g.setFont(10.0f);
        g.setColour(Palette::ink.withAlpha(.4f));
        g.drawText(r.sub, w - 54, 0, 48, h, Justification::centredRight);
    }
}

void BrowserPanel::listBoxItemClicked(int row, const MouseEvent& event) {
    if (!isPositiveAndBelow(row, (int)rows.size())) return;
    if (rows[(size_t)row].isGroup) {
        if (!event.mods.isPopupMenu()) triggerRow(row);
        return;
    }
    if (!event.mods.isPopupMenu()) return;
    showLibraryMenu(rows[(size_t)row].file);
}

void BrowserPanel::showLibraryMenu(File file) {
    PopupMenu menu;
    if (file.existsAsFile()) menu.addItem(1, favourites.contains(file.getFullPathName()) ? "Remove favorite" : "Add favorite");
    menu.addItem(2, "Match project tempo when available", true, previewTempoSync);
    menu.addItem(3, "Open local sounds folder");
    menu.showMenuAsync(PopupMenu::Options(), [safe = SafePointer<BrowserPanel>(this), file](int id) {
        if (!safe) return;
        if (id == 1 && file.existsAsFile()) safe->toggleFavourite(file);
        if (id == 2) { safe->stopPreview(); safe->previewTempoSync = !safe->previewTempoSync; }
        if (id == 3) {
            const auto folder = safe->library();
            if (folder.createDirectory().wasOk()) folder.revealToUser();
        }
    });
}

void BrowserPanel::listBoxItemDoubleClicked(int row, const MouseEvent&) {
    triggerRow(row);
}

var BrowserPanel::getDragSourceDescription(const SparseSet<int>& selectedRows) {
    if (selectedRows.isEmpty()) return {};
    int idx = selectedRows[0];
    if (idx < 0 || idx >= (int)rows.size()) return {};
    auto& r = rows[(size_t)idx];
    if (r.isGroup || r.backlog) return {};
    if (r.file.existsAsFile() && !isPreset(r.file)) return "FILE:" + r.file.getFullPathName();
    if (activeTab == 0) return "PLUGIN:" + r.typeId + "|" + r.desc.createIdentifierString();
    return {};
}

void BrowserPanel::mouseDown(const MouseEvent& e) {
    if (e.mods.isPopupMenu()) { showLibraryMenu(selectedFile()); return; }
    for (int i = 0; i < 3; ++i)
        if (tabRect(i).contains(e.getPosition())) { stopPreview(); activeTab = i; rebuild(); return; }
    if (previewPlayRect().contains(e.getPosition())) { audition(); return; }
    if (previewAddRect().contains(e.getPosition())) { triggerRow(list.getSelectedRow()); return; }
}

void BrowserPanel::paint(Graphics& g) {
    auto r = getLocalBounds().toFloat().reduced(.5f);
    g.setColour(Palette::panel);
    g.fillRoundedRectangle(r, 7.0f);
    g.setColour(Palette::border);
    g.drawRoundedRectangle(r, 7.0f, 1.0f);

    g.setColour(Palette::ink.withAlpha(.85f));
    g.setFont(FontOptions(12.0f, Font::bold));
    g.drawText("Browser", 12, 6, 110, 22, Justification::centredLeft);

    // Actual underline tabs (not buttons)
    const char* names[] = { "Plugins", "Files", "Sounds" };
    g.setColour(Palette::border);
    g.drawHorizontalLine(58, 12.0f, (float)getWidth() - 12.0f);
    for (int i = 0; i < 3; ++i) {
        auto tr = tabRect(i);
        bool on = (i == activeTab);
        g.setFont(FontOptions(12.0f, on ? Font::bold : Font::plain));
        g.setColour(on ? Palette::ink : Palette::ink.withAlpha(.5f));
        g.drawText(names[i], tr, Justification::centred);
        if (on) { g.setColour(Palette::accent); g.fillRect(tr.getX() + 4, tr.getBottom() - 2, tr.getWidth() - 8, 2); }
    }

    // Bottom preview card
    int py = getHeight() - 78;
    g.setColour(Palette::border);
    g.drawHorizontalLine(py, 10.0f, (float)getWidth() - 10.0f);
    g.setColour(Palette::recessed);
    g.fillRoundedRectangle(12.0f, (float)py + 6.0f, (float)getWidth() - 24.0f, 26.0f, 4.0f);
    g.setColour(Palette::ink.withAlpha(.42f));
    g.setFont(10.0f);
    auto message = previewStatus;
    if (!preview && activeTab == 2 && rows.empty()) message = "Right-click to open local sounds";
    else if (!preview && selectedFile().existsAsFile() && !isPreset(selectedFile()) && !selectedFile().hasFileExtension("mid;midi")
             && message == "Select an audio file to preview")
        message = previewTempoSync ? "Ready - match tempo if tagged" : "Ready - original tempo";
    g.drawText(message, 12, py + 6, getWidth() - 24, 26, Justification::centred, true);
    auto pr = previewPlayRect().toFloat();
    g.setColour(Colour(0xff212e37));
    g.fillEllipse(pr);
    g.setColour(Colour(0xff2c3d48));
    g.drawEllipse(pr, 1.0f);
    Path tri;
    tri.addTriangle(pr.getCentreX() - 3.0f, pr.getCentreY() - 4.5f, pr.getCentreX() - 3.0f, pr.getCentreY() + 4.5f, pr.getCentreX() + 5.0f, pr.getCentreY());
    g.setColour(Palette::ink);
    if (preview) g.fillRect(pr.withSizeKeepingCentre(8.0f, 8.0f));
    else g.fillPath(tri);

    String selTitle = "Select an item", selSub = "Double-click to insert";
    int sr = list.getSelectedRow();
    if (sr >= 0 && sr < (int)rows.size() && !rows[(size_t)sr].isGroup) {
        selTitle = rows[(size_t)sr].label;
        selSub = rows[(size_t)sr].sub;
    }
    g.setColour(Palette::ink);
    g.setFont(FontOptions(11.5f, Font::bold));
    g.drawText(selTitle, 44, getHeight() - 42, getWidth() - 90, 15, Justification::centredLeft);
    g.setColour(Palette::ink.withAlpha(.5f));
    g.setFont(10.0f);
    g.drawText(selSub, 44, getHeight() - 27, getWidth() - 90, 13, Justification::centredLeft);

    auto ar = previewAddRect().toFloat();
    g.setColour(Colour(0xff1f8f6b));
    g.fillRoundedRectangle(ar, 4.0f);
    g.setColour(Colours::white);
    g.setFont(FontOptions(14.0f, Font::bold));
    g.drawText("+", ar, Justification::centred);
}

void BrowserPanel::paintOverChildren(Graphics& g) {
    // Magnifying glass icon inside search field
    auto sb = search.getBounds().toFloat();
    g.setColour(Palette::ink.withAlpha(.45f));
    g.drawEllipse(sb.getX() + 8.0f, sb.getY() + 7.0f, 8.0f, 8.0f, 1.3f);
    g.drawLine(sb.getX() + 14.5f, sb.getY() + 13.5f, sb.getX() + 18.0f, sb.getY() + 17.0f, 1.3f);
}

void BrowserPanel::resized() {
    dockButton.setBounds(getWidth() - 70, 6, 38, 20);
    hideButton.setBounds(getWidth() - 28, 6, 20, 20);
    search.setBounds(12, 68, getWidth() - 24, 26);
    list.setBounds(10, 102, getWidth() - 20, jmax(40, getHeight() - 186));
}

} // namespace minidaw
