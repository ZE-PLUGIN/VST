#include "PluginProcessor.h"
#include "PluginEditor.h"

RepiqueProcessor::RepiqueProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "STATE", createLayout())
{
    auto get = [this] (const char* id) { return apvts.getRawParameterValue (id); };

    raw = { get ("interval"), get ("offset"), get ("chance"), get ("gate"),
            get ("grid"), get ("notriplets"), get ("variation"), get ("varmode"),
            get ("repeat"), get ("pitch"), get ("pitchdecay"), get ("filteron"),
            get ("filterfreq"), get ("filterwidth"), get ("mode"), get ("volume"),
            get ("decay") };

    engine.setSeed ((std::uint32_t) juce::Random::getSystemRandom().nextInt());
}

juce::AudioProcessorValueTreeState::ParameterLayout RepiqueProcessor::createLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout layout;

    auto id = [] (const char* name) { return ParameterID { name, 1 }; };

    auto choice = [&] (const char* pid, const char* name, StringArray items, int def)
    {
        layout.add (std::make_unique<AudioParameterChoice> (id (pid), String::fromUTF8 (name), items, def));
    };

    auto toggle = [&] (const char* pid, const char* name, bool def)
    {
        layout.add (std::make_unique<AudioParameterBool> (id (pid), String::fromUTF8 (name), def));
    };

    auto integer = [&] (const char* pid, const char* name, int lo, int hi, int def, String suffix)
    {
        layout.add (std::make_unique<AudioParameterInt> (
            id (pid), String::fromUTF8 (name), lo, hi, def,
            AudioParameterIntAttributes().withStringFromValueFunction (
                [suffix] (int v, int) { return String (v) + suffix; })));
    };

    auto number = [&] (const char* pid, const char* name, NormalisableRange<float> range,
                       float def, String suffix, int decimals)
    {
        layout.add (std::make_unique<AudioParameterFloat> (
            id (pid), String::fromUTF8 (name), range, def,
            AudioParameterFloatAttributes()
                .withStringFromValueFunction ([suffix, decimals] (float v, int)
                {
                    return (decimals == 0 ? String (roundToInt (v)) : String (v, decimals)) + suffix;
                })
                .withValueFromStringFunction ([] (const String& s) { return s.getFloatValue(); })));
    };

    // A ordem dos itens precisa bater com as tabelas do motor DSP
    choice ("interval", "Interval",
            { "1/32", "1/16", "1/8", "1/4", "1/2", "1 Bar", "2 Bars", "4 Bars" }, 5);
    integer ("offset", "Offset", 0, 15, 0, "/16");
    number ("chance", "Chance", { 0.0f, 100.0f }, 100.0f, " %", 0);
    integer ("gate", "Gate", 1, 64, 4, "/16");
    choice ("grid", "Grid",
            { "1/64", "1/48", "1/32", "1/24", "1/16", "1/12", "1/8", "1/6", "1/4", "1/3", "1/2" }, 4);
    toggle ("notriplets", "No Triplets", false);
    integer ("variation", "Variation", 0, 10, 0, "");
    choice ("varmode", "Variation Mode", { "Trigger", "1/4", "1/8", "1/16", "Auto" }, 0);
    toggle ("repeat", "Repeat", false);
    number ("pitch", "Pitch", { 0.0f, 12.0f, 0.01f }, 0.0f, " st abaixo", 1);
    number ("pitchdecay", "Pitch Decay", { 0.0f, 100.0f }, 0.0f, " %", 0);
    toggle ("filteron", "Filtro", false);

    NormalisableRange<float> freqRange { 50.0f, 18000.0f };
    freqRange.setSkewForCentre (1000.0f);
    number ("filterfreq", "Filter Freq", freqRange, 1000.0f, " Hz", 0);
    number ("filterwidth", "Filter Width", { 0.5f, 9.0f, 0.01f }, 4.0f, " oit", 1);

    choice ("mode", "Mix Mode", { "Mix", "Insert", "Gate" }, 1);
    number ("volume", "Volume", { -60.0f, 6.0f, 0.1f }, 0.0f, " dB", 1);
    number ("decay", "Decay", { 0.0f, 100.0f }, 0.0f, " %", 0);

    return layout;
}

br::Params RepiqueProcessor::readParams() const
{
    br::Params p;
    auto asInt = [] (const std::atomic<float>* v) { return juce::roundToInt (v->load()); };
    auto asBool = [] (const std::atomic<float>* v) { return v->load() > 0.5f; };

    p.interval      = asInt (raw.interval);
    p.offset        = asInt (raw.offset);
    p.chance        = raw.chance->load() * 0.01f;
    p.gate          = asInt (raw.gate);
    p.grid          = asInt (raw.grid);
    p.noTriplets    = asBool (raw.noTriplets);
    p.variation     = asInt (raw.variation);
    p.variationMode = static_cast<br::VariationMode> (asInt (raw.variationMode));
    p.repeat        = asBool (raw.repeat);
    p.pitch         = raw.pitch->load();
    p.pitchDecay    = raw.pitchDecay->load() * 0.01f;
    p.filterOn      = asBool (raw.filterOn);
    p.filterFreq    = raw.filterFreq->load();
    p.filterWidth   = raw.filterWidth->load();
    p.mode          = static_cast<br::OutputMode> (asInt (raw.mode));
    p.volumeDb      = raw.volume->load();
    p.decay         = raw.decay->load() * 0.01f;
    return p;
}

br::Transport RepiqueProcessor::readTransport (int numSamples)
{
    br::Transport t;

    // No app Standalone não há DAW: usa um relógio interno a 120 BPM
    if (wrapperType == wrapperType_Standalone)
    {
        t.playing = true;
        t.ppq = standalonePpq;
        standalonePpq += numSamples * t.bpm / (60.0 * getSampleRate());
        return t;
    }

    if (auto* head = getPlayHead())
    {
        if (const auto position = head->getPosition())
        {
            if (const auto bpm = position->getBpm())
                t.bpm = *bpm;

            if (const auto signature = position->getTimeSignature())
            {
                t.numerator = signature->numerator;
                t.denominator = signature->denominator;
            }

            if (const auto ppq = position->getPpqPosition())
            {
                t.ppq = *ppq;
                t.playing = position->getIsPlaying();
            }
        }
    }

    return t;
}

void RepiqueProcessor::prepareToPlay (double sampleRate, int)
{
    engine.prepare (sampleRate, juce::jmax (1, getTotalNumOutputChannels()));
    standalonePpq = 0.0;
}

bool RepiqueProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();

    return (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo())
        && layouts.getMainInputChannelSet() == out;
}

void RepiqueProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    for (int ch = getTotalNumInputChannels(); ch < getTotalNumOutputChannels(); ++ch)
        buffer.clear (ch, 0, buffer.getNumSamples());

    engine.process (buffer.getArrayOfWritePointers(),
                    juce::jmin (buffer.getNumChannels(), getTotalNumOutputChannels()),
                    buffer.getNumSamples(),
                    readParams(),
                    readTransport (buffer.getNumSamples()));

    repeatingNow.store (engine.isRepeating(), std::memory_order_relaxed);
}

juce::AudioProcessorEditor* RepiqueProcessor::createEditor()
{
    return new RepiqueEditor (*this);
}

void RepiqueProcessor::getStateInformation (juce::MemoryBlock& destination)
{
    const auto state = apvts.copyState();

    if (const auto xml = state.createXml())
        copyXmlToBinary (*xml, destination);
}

void RepiqueProcessor::setStateInformation (const void* data, int size)
{
    if (const auto xml = getXmlFromBinary (data, size))
    {
        if (xml->hasTagName (apvts.state.getType()))
        {
            apvts.replaceState (juce::ValueTree::fromXml (*xml));

            // Não reabrir um projeto com o loop travado
            if (auto* repeat = apvts.getParameter ("repeat"))
                repeat->setValueNotifyingHost (0.0f);
        }
    }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new RepiqueProcessor();
}
