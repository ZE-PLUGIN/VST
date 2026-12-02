#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include <atomic>

#include "dsp/RepeatEngine.h"

class RepiqueProcessor final : public juce::AudioProcessor
{
public:
    RepiqueProcessor();

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    void reset() override { engine.reset(); }
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using juce::AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Repique"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    juce::AudioProcessorValueTreeState apvts;
    std::atomic<bool> repeatingNow { false }; // lido pela interface

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    br::Params readParams() const;
    br::Transport readTransport (int numSamples);

    struct Raw
    {
        std::atomic<float>* interval;  std::atomic<float>* offset;
        std::atomic<float>* chance;    std::atomic<float>* gate;
        std::atomic<float>* grid;      std::atomic<float>* noTriplets;
        std::atomic<float>* variation; std::atomic<float>* variationMode;
        std::atomic<float>* repeat;    std::atomic<float>* pitch;
        std::atomic<float>* pitchDecay; std::atomic<float>* filterOn;
        std::atomic<float>* filterFreq; std::atomic<float>* filterWidth;
        std::atomic<float>* mode;      std::atomic<float>* volume;
        std::atomic<float>* decay;
    } raw {};

    br::RepeatEngine engine;
    double standalonePpq = 0.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RepiqueProcessor)
};
