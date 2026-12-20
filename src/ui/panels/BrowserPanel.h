#pragma once

#include <JuceHeader.h>
#include <tracktion_engine/tracktion_engine.h>
#include <functional>
#include <memory>
#include <set>
#include <vector>

namespace minidaw {

namespace te = tracktion;
class Session;

class BrowserPanel : public juce::Component, private juce::ListBoxModel, private juce::Timer {
public:
    bool dockRight = false;
    std::function<void()> onToggleDock, onHide;
    std::function<void(const juce::String&, const juce::PluginDescription&)> onAddPlugin;
    std::function<void(const juce::File&)> onImportFile, onPreset;

    explicit BrowserPanel(Session& session);
    ~BrowserPanel() override;

    juce::File presetFolder() const;
    void stopPreview();
    void refresh();
    void showLibraryMenu(juce::File file = {});

    struct HardwareRow {
        juce::String label, sub;
        bool isGroup = false, expanded = false;
        int indent = 0;
    };
    int currentTab() const noexcept { return activeTab; }
    void setActiveTab(int tab);
    int totalRows() const noexcept { return (int)rows.size(); }
    int currentSelectedRow() const { return list.getSelectedRow(); }
    void selectRowByIndex(int idx);
    void activateSelectedRow();
    void auditionSelectedRow();
    std::vector<HardwareRow> rowsWindow(int centerRow, int maxCount, int& outStartIndex) const;

    void mouseDown(const juce::MouseEvent& e) override;
    void paint(juce::Graphics& g) override;
    void paintOverChildren(juce::Graphics& g) override;
    void resized() override;

private:
    struct Row {
        bool isGroup = false, expanded = true, backlog = false;
        int indent = 0;
        juce::String id, label, sub, typeId;
        juce::PluginDescription desc;
        juce::File file;
    };

    static constexpr auto audioFiles = "*.wav;*.flac;*.aif;*.aiff;*.ogg;*.mp3";

    Session& s;
    juce::TextEditor search;
    juce::ListBox list { "Browser", this };
    juce::TextButton dockButton { "<->" }, hideButton { "x" };
    int activeTab = 0; // 0 Plugins, 1 Files, 2 Sounds
    std::set<juce::String> collapsed;
    juce::StringArray favourites;
    std::unique_ptr<te::Edit> preview;
    juce::File previewFile;
    juce::String previewStatus = "Select an audio file to preview";
    bool previewTempoSync = true;
    std::vector<Row> rows;

    static bool isPreset(const juce::File& file);
    juce::File library() const;
    juce::File selectedFile() const;
    void toggleFavourite(juce::File file);
    void audition();
    void timerCallback() override;

    juce::Rectangle<int> tabRect(int i) const;
    juce::Rectangle<int> previewPlayRect() const;
    juce::Rectangle<int> previewAddRect() const;

    void addGroup(const juce::String& id, const juce::String& name, bool backlog, std::vector<Row>& children);
    void rebuild();
    void triggerRow(int idx);

    int getNumRows() override;
    void selectedRowsChanged(int) override;
    void paintListBoxItem(int row, juce::Graphics& g, int w, int h, bool selected) override;
    void listBoxItemClicked(int row, const juce::MouseEvent& event) override;
    void listBoxItemDoubleClicked(int row, const juce::MouseEvent&) override;
    juce::var getDragSourceDescription(const juce::SparseSet<int>& selectedRows) override;
};

} // namespace minidaw
