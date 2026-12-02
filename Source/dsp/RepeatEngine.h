// Motor de áudio do Repique. C++17 puro, sem JUCE, para poder ser testado isoladamente.
#pragma once

#include <array>
#include <cstdint>
#include <vector>

namespace br
{
enum class VariationMode { Trigger = 0, Quarter, Eighth, Sixteenth, Auto };
enum class OutputMode    { Mix = 0, Insert, Gate };

// Intervalos: 1/32 .. 1/2 são valores de nota; os três últimos dependem do compasso.
constexpr int kNumIntervals = 8;

// Divisões do Grid, da menor para a maior, em semínimas.
constexpr int kNumGrids = 11;
constexpr std::array<double, kNumGrids> kGridQuarters {
    4.0 / 64, 4.0 / 48, 4.0 / 32, 4.0 / 24, 4.0 / 16, 4.0 / 12,
    4.0 / 8,  4.0 / 6,  4.0 / 4,  4.0 / 3,  4.0 / 2 };
constexpr std::array<bool, kNumGrids> kGridIsTriplet {
    false, true, false, true, false, true, false, true, false, true, false };

struct Params
{
    int   interval        = 5;     // índice: 5 = 1 compasso
    int   offset          = 0;     // em semicolcheias (0..15)
    float chance          = 1.0f;  // 0..1
    int   gate            = 4;     // em semicolcheias (1..64)
    int   grid            = 4;     // índice em kGridQuarters: 4 = 1/16
    bool  noTriplets      = false;
    int   variation       = 0;     // 0..10
    VariationMode variationMode = VariationMode::Trigger;
    bool  repeat          = false; // captura imediata e segura o loop
    float pitch           = 0.0f;  // semitons PARA BAIXO (0..12)
    float pitchDecay      = 0.0f;  // 0..1
    bool  filterOn        = false;
    float filterFreq      = 1000.0f; // Hz, centro
    float filterWidth     = 4.0f;    // largura em oitavas
    OutputMode mode       = OutputMode::Insert;
    float volumeDb        = 0.0f;
    float decay           = 0.0f;  // 0..1
};

struct Transport
{
    bool   playing   = false;
    double bpm       = 120.0;
    double ppq       = 0.0;  // posição, em semínimas, da primeira amostra do bloco
    int    numerator = 4;
    int    denominator = 4;
};

double intervalInQuarters (int index, int numerator, int denominator);

class RepeatEngine
{
public:
    // Aloca toda a memória. Não chamar na thread de áudio.
    void prepare (double sampleRate, int numChannels);
    void reset();
    void setSeed (std::uint32_t seed) { rngState = seed != 0 ? seed : 1u; }

    // Processa no próprio buffer. Seguro para tempo real (sem alocação nem lock).
    void process (float* const* io, int numChannels, int numSamples,
                  const Params& params, const Transport& transport);

    bool isRepeating() const { return repeating; }

private:
    static constexpr int kMaxChannels = 2;
    static constexpr double kMinBpm = 20.0;

    struct Voice
    {
        std::array<std::vector<float>, kMaxChannels> buffer;
        bool      active = false;
        bool      held = false;       // criada pelo botão Repeat
        long long elapsed = 0;        // amostras desde o disparo
        long long gateLength = 0;
        int       written = 0;
        int       sliceLength = 0;    // trecho lido do buffer
        long long sliceOutLength = 0; // duração na saída (maior se o pitch desce)
        long long slicePos = 0;
        double    rate = 1.0;
        float     gain = 1.0f;
        int       repeatIndex = 0;    // 0 = captura
        int       gridOffset = 0;     // deslocamento sorteado pelo Variation
        long long variationStep = 0;
        long long releaseLeft = -1;   // >= 0 quando está sendo interrompida
    };

    float nextRandom();
    int   drawGridOffset (int variation);
    int   gridSamples (const Params&, int gridOffset, double bpm) const;
    void  startVoice (const Params&, double bpm, bool held);
    void  releaseVoice (Voice&);
    void  beginNextSlice (Voice&, const Params&, double bpm);
    void  renderVoice (Voice&, const float* in, float* wet, int numChannels,
                       const Params&, double bpm, float& presence);

    struct Svf
    {
        float ic1 = 0.0f, ic2 = 0.0f;
        void  clear() { ic1 = ic2 = 0.0f; }
        float tick (float v0, float g, bool highPass);
    };

    double sr = 44100.0;
    int channels = 2;
    int capacity = 0;
    int fadeSamples = 88;
    std::array<Voice, 2> voices;
    int current = 0;

    bool      schedulePrimed = false;
    long long lastTriggerIndex = 0;
    double    expectedPpq = 0.0;
    double    lastInterval = 0.0, lastOffset = 0.0;
    bool      lastRepeat = false;
    bool      repeating = false;

    std::array<Svf, kMaxChannels> highPass, lowPass;
    float smoothFreq = 1000.0f, smoothWidth = 4.0f;
    float smoothVolume = 1.0f, smoothDryBase = 1.0f, smoothInsert = 1.0f, smoothFilterMix = 0.0f;
    bool  smoothersPrimed = false;
    std::uint32_t rngState = 0x9E3779B9u;
};
} // namespace br
