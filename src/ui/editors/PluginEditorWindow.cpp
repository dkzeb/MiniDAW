#include "ui/editors/PluginEditorWindow.h"
#include "ui/editors/EqualiserEditor.h"
#include "ui/theme/Theme.h"

namespace minidaw {

using namespace juce;

PluginEditorWindow::PluginEditorWindow(te::Plugin::Ptr p, std::unique_ptr<Component> editor)
    : DocumentWindow(p->getName(), Palette::panel, closeButton), plugin(p) {
    setUsingNativeTitleBar(true);
    setContentOwned(editor.release(), true);
    centreWithSize(getWidth(), getHeight());
    setResizable(true, false);
    setVisible(true);
}

PluginEditorWindow::~PluginEditorWindow() {
    clearContentComponent();
}

void PluginEditorWindow::closeButtonPressed() {
    setVisible(false);
}

ParameterPanel::ParameterPanel(te::Plugin::Ptr p) : plugin(p) {
    for (auto* param : p->getAutomatableParameters()) {
        auto* label = labels.add(new Label({}, param->getParameterName()));
        addAndMakeVisible(label);
        auto* slider = sliders.add(new Slider(Slider::LinearHorizontal, Slider::TextBoxRight));
        auto range = param->getValueRange();
        if (range.getLength() <= 0) continue;
        slider->setRange(range.getStart(), range.getEnd());
        slider->setValue(param->getCurrentValue(), dontSendNotification);
        slider->textFromValueFunction = [param](double v) { return param->valueToString((float)v); };
        slider->onDragStart = [param] { param->getEdit().getUndoManager().beginNewTransaction("Plugin parameter"); };
        slider->onValueChange = [param, slider] { param->setParameter((float)slider->getValue(), sendNotification); };
        slider->addMouseListener(midiLearnListeners.add(new MidiLearnMouseListener(
            [pPtr = te::AutomatableParameter::Ptr(param)]() { return pPtr; })), false);
        addAndMakeVisible(slider);
    }
    setSize(600, jmax(100, labels.size() * 32));
}

void ParameterPanel::resized() {
    for (int i = 0; i < labels.size(); ++i) {
        labels[i]->setBounds(8, i * 32, 200, 30);
        sliders[i]->setBounds(210, i * 32, getWidth() - 220, 30);
    }
}

std::unique_ptr<Component> PluginEditorFactory::createEditor(te::Plugin::Ptr plugin) {
    std::unique_ptr<Component> editor;
    if (auto* external = dynamic_cast<te::ExternalPlugin*>(plugin.get())) {
        if (auto* instance = external->getAudioPluginInstance()) {
            editor.reset(instance->createEditorAndMakeActive());
            if (!editor)
                editor = std::make_unique<GenericAudioProcessorEditor>(*instance);
        }
    }
    if (auto* eq = dynamic_cast<te::EqualiserPlugin*>(plugin.get())) {
        editor = std::make_unique<EqualiserEditor>(*eq);
    }
    if (!editor) {
        auto view = std::make_unique<Viewport>();
        view->setViewedComponent(new ParameterPanel(plugin), true);
        view->setSize(620, 450);
        editor = std::move(view);
    }
    return editor;
}

} // namespace minidaw
