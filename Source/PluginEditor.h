#pragma once

#include <memory>
#include <vector>

#include "PluginProcessor.h"

class RepiqueEditor final : public juce::AudioProcessorEditor,
                            private juce::Timer
{
public:
    explicit RepiqueEditor (RepiqueProcessor&);
    ~RepiqueEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    using State = juce::AudioProcessorValueTreeState;

    // Bloco de tamanho fixo (o desenho de referência). O editor o reduz ou amplia
    // para caber na janela que o host der, então nada fica cortado.
    class Content final : public juce::Component
    {
    public:
        explicit Content (RepiqueEditor& o) : owner (o) {}
        void paint (juce::Graphics& g) override { owner.paintContent (g); }

    private:
        RepiqueEditor& owner;
    };

    struct Control
    {
        std::unique_ptr<juce::Label> label;
        std::unique_ptr<juce::Component> component;
        std::unique_ptr<State::SliderAttachment> slider;
        std::unique_ptr<State::ComboBoxAttachment> combo;
        std::unique_ptr<State::ButtonAttachment> button;
        int column = 0, height = 0;
    };

    void addKnob (int column, const char* id, const char* title);
    void addChoice (int column, const char* id, const char* title);
    void addToggle (int column, const char* id, const char* title);
    void addLabel (Control&, const char* title);
    void layoutContent();
    void paintContent (juce::Graphics&);
    void timerCallback() override;

    RepiqueProcessor& plugin;
    juce::LookAndFeel_V4 lookAndFeel;
    Content content { *this };
    std::vector<Control> controls;
    bool ledOn = false;
    float contentScale = 1.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RepiqueEditor)
};
