#include "RepeatEngine.h"

#include <algorithm>
#include <cmath>

namespace br
{
namespace
{
    constexpr double kPi = 3.14159265358979323846;
    constexpr float  kButterworthK = 1.41421356f;
    constexpr double kMaxPitchStep = 4.0;  // semitons por repetição com Pitch Decay no máximo
    constexpr double kMaxPitchDown = 36.0;
}

double intervalInQuarters (int index, int numerator, int denominator)
{
    constexpr std::array<double, 5> notes { 0.125, 0.25, 0.5, 1.0, 2.0 };
    index = std::clamp (index, 0, kNumIntervals - 1);

    if (index < 5)
        return notes[(size_t) index];

    const double bar = 4.0 * std::max (1, numerator) / std::max (1, denominator);
    return bar * (double) (1 << (index - 5)); // 1, 2 ou 4 compassos
}

void RepeatEngine::prepare (double sampleRate, int numChannels)
{
    sr = sampleRate;
    channels = std::clamp (numChannels, 1, kMaxChannels);
    fadeSamples = std::max (1, (int) std::lround (sr * 0.002));

    // O maior grid (2 semínimas) no menor andamento aceito.
    capacity = (int) std::ceil (kGridQuarters.back() * 60.0 / kMinBpm * sr) + 4;

    for (auto& v : voices)
        for (auto& b : v.buffer)
            b.assign ((size_t) capacity, 0.0f);

    reset();
}

void RepeatEngine::reset()
{
    for (auto& v : voices)
    {
        v.active = false;
        v.releaseLeft = -1;
    }

    current = 0;
    schedulePrimed = false;
    lastRepeat = false;
    repeating = false;
    smoothersPrimed = false;

    for (auto& f : highPass) f.clear();
    for (auto& f : lowPass)  f.clear();
}

float RepeatEngine::nextRandom()
{
    // xorshift32: barato, determinístico e sem alocação
    rngState ^= rngState << 13;
    rngState ^= rngState >> 17;
    rngState ^= rngState << 5;
    return (float) (rngState >> 8) * (1.0f / 16777216.0f); // [0, 1)
}

int RepeatEngine::drawGridOffset (int variation)
{
    const int range = (int) std::lround (std::clamp (variation, 0, 10) / 10.0 * (kNumGrids - 1) / 2.0);

    if (range == 0)
        return 0;

    return std::min (range, (int) (nextRandom() * (float) (2 * range + 1)) - range);
}

int RepeatEngine::gridSamples (const Params& p, int gridOffset, double bpm) const
{
    int index = std::clamp (p.grid + (p.variation > 0 ? gridOffset : 0), 0, kNumGrids - 1);

    if (p.noTriplets && kGridIsTriplet[(size_t) index])
        --index; // toda tercina tem uma divisão binária logo abaixo

    const double samples = kGridQuarters[(size_t) index] * 60.0 / bpm * sr;
    return std::clamp ((int) std::lround (samples), 8, capacity - 2);
}

void RepeatEngine::releaseVoice (Voice& v)
{
    if (v.active && v.releaseLeft < 0)
        v.releaseLeft = fadeSamples;
}

void RepeatEngine::startVoice (const Params& p, double bpm, bool held)
{
    releaseVoice (voices[(size_t) current]);
    current = 1 - current;

    auto& v = voices[(size_t) current];
    v.active = true;
    v.held = held;
    v.elapsed = 0;
    v.written = 0;
    v.slicePos = 0;
    v.repeatIndex = 0;
    v.rate = 1.0;
    v.gain = 1.0f;
    v.variationStep = 0;
    v.releaseLeft = -1;
    v.gridOffset = p.variationMode == VariationMode::Trigger ? drawGridOffset (p.variation) : 0;
    v.sliceLength = gridSamples (p, v.gridOffset, bpm);
    v.sliceOutLength = v.sliceLength;
    v.gateLength = std::llround (std::max (1, p.gate) * 0.25 * 60.0 / bpm * sr);
}

void RepeatEngine::beginNextSlice (Voice& v, const Params& p, double bpm)
{
    ++v.repeatIndex;
    v.slicePos = 0;

    if (p.variationMode == VariationMode::Auto)
    {
        v.gridOffset = drawGridOffset (p.variation);
    }
    else if (p.variationMode != VariationMode::Trigger)
    {
        const double period = p.variationMode == VariationMode::Quarter ? 1.0
                            : p.variationMode == VariationMode::Eighth  ? 0.5
                                                                        : 0.25;
        const auto step = (long long) ((double) v.elapsed / (period * 60.0 / bpm * sr) + 1.0e-3);

        if (step != v.variationStep)
        {
            v.variationStep = step;
            v.gridOffset = drawGridOffset (p.variation);
        }
    }

    v.sliceLength = gridSamples (p, v.gridOffset, bpm);

    const double semitonesDown = std::min (kMaxPitchDown,
        std::max (0.0, (double) p.pitch)
            + std::clamp ((double) p.pitchDecay, 0.0, 1.0) * kMaxPitchStep * (v.repeatIndex - 1));

    v.rate = std::pow (2.0, -semitonesDown / 12.0);
    v.sliceOutLength = std::llround (v.sliceLength / v.rate);
    v.gain = std::pow (1.0f - 0.6f * std::clamp (p.decay, 0.0f, 1.0f), (float) (v.repeatIndex - 1));
}

void RepeatEngine::renderVoice (Voice& v, const float* in, float* wet, int numChannels,
                                const Params& p, double bpm, float& presence)
{
    if (! v.active)
        return;

    // Grava continuamente, assim o Variation pode aumentar o grid depois da captura.
    if (v.written < capacity)
    {
        for (int ch = 0; ch < numChannels; ++ch)
            v.buffer[(size_t) ch][(size_t) v.written] = in[ch];

        ++v.written;
    }

    if (v.slicePos >= v.sliceOutLength)
        beginNextSlice (v, p, bpm);

    if (v.repeatIndex > 0)
    {
        const auto outLen = v.sliceOutLength;
        const float fade = (float) std::max (1LL, std::min ((long long) fadeSamples, outLen / 4));
        const float sliceEnv = std::min ({ 1.0f,
                                           (float) (v.slicePos + 1) / fade,
                                           (float) (outLen - v.slicePos) / fade });

        // Envelope do episódio todo (entrada, fim do gate ou interrupção).
        const auto sinceFirstRepeat = v.elapsed;
        float episodeEnv = 1.0f;

        if (v.repeatIndex == 1)
            episodeEnv = std::min (1.0f, (float) (v.slicePos + 1) / fade);

        if (! v.held)
            episodeEnv = std::min (episodeEnv,
                                   (float) (v.gateLength - sinceFirstRepeat) / (float) fadeSamples);

        if (v.releaseLeft >= 0)
            episodeEnv *= (float) v.releaseLeft / (float) fadeSamples;

        episodeEnv = std::max (0.0f, episodeEnv);

        const double readPos = (double) v.slicePos * v.rate;
        const int i0 = std::min ((int) readPos, v.sliceLength - 1);
        const int i1 = std::min (i0 + 1, v.sliceLength - 1);
        const float frac = (float) (readPos - (double) i0);

        for (int ch = 0; ch < numChannels; ++ch)
        {
            const auto& b = v.buffer[(size_t) ch];
            const float s = b[(size_t) i0] + frac * (b[(size_t) i1] - b[(size_t) i0]);
            wet[ch] += s * sliceEnv * episodeEnv * v.gain;
        }

        presence = std::min (1.0f, presence + episodeEnv);
    }

    ++v.slicePos;
    ++v.elapsed;

    if (v.releaseLeft > 0)
        --v.releaseLeft;

    if (v.releaseLeft == 0 || (! v.held && v.elapsed >= v.gateLength))
        v.active = false;
}

float RepeatEngine::Svf::tick (float v0, float g, bool isHighPass)
{
    // Filtro de variável de estado (topologia TPT), resposta Butterworth
    const float a1 = 1.0f / (1.0f + g * (g + kButterworthK));
    const float a2 = g * a1;
    const float a3 = g * a2;
    const float v3 = v0 - ic2;
    const float v1 = a1 * ic1 + a2 * v3;
    const float v2 = ic2 + a2 * ic1 + a3 * v3;
    ic1 = 2.0f * v1 - ic1;
    ic2 = 2.0f * v2 - ic2;
    return isHighPass ? v0 - kButterworthK * v1 - v2 : v2;
}

void RepeatEngine::process (float* const* io, int numChannels, int numSamples,
                            const Params& p, const Transport& t)
{
    if (capacity == 0 || numSamples <= 0)
        return;

    const int nch = std::clamp (numChannels, 1, channels);
    const double bpm = std::max (kMinBpm, t.bpm);
    const double ppqPerSample = bpm / (60.0 * sr);
    const double interval = intervalInQuarters (p.interval, t.numerator, t.denominator);
    const double offset = p.offset * 0.25;

    auto triggerIndexAt = [&] (double ppq)
    {
        return (long long) std::floor ((ppq - offset) / interval + 1.0e-9);
    };

    if (! t.playing)
    {
        schedulePrimed = false;
    }
    else if (! schedulePrimed
             || std::abs (t.ppq - expectedPpq) > 0.01   // salto ou loop do transporte
             || interval != lastInterval || offset != lastOffset)
    {
        lastTriggerIndex = triggerIndexAt (t.ppq - ppqPerSample);
        schedulePrimed = true;
        lastInterval = interval;
        lastOffset = offset;
    }

    expectedPpq = t.ppq + numSamples * ppqPerSample;

    // Alvos suavizados para evitar estalos em mudanças de parâmetro
    const float volumeTarget = p.volumeDb <= -59.9f ? 0.0f : std::pow (10.0f, p.volumeDb / 20.0f);
    const float dryBaseTarget = p.mode == OutputMode::Gate ? 0.0f : 1.0f;
    const float insertTarget = p.mode == OutputMode::Insert ? 1.0f : 0.0f;
    const float filterTarget = p.filterOn ? 1.0f : 0.0f;
    const float smoothing = 1.0f - (float) std::exp (-1.0 / (0.005 * sr));

    if (! smoothersPrimed)
    {
        smoothVolume = volumeTarget;
        smoothDryBase = dryBaseTarget;
        smoothInsert = insertTarget;
        smoothFilterMix = filterTarget;
        smoothFreq = p.filterFreq;
        smoothWidth = p.filterWidth;
        smoothersPrimed = true;
    }

    float gHigh = 0.0f, gLow = 0.0f;

    for (int n = 0; n < numSamples; ++n)
    {
        if (p.repeat != lastRepeat)
        {
            if (p.repeat)
                startVoice (p, bpm, true);
            else if (voices[(size_t) current].held)
                releaseVoice (voices[(size_t) current]);

            lastRepeat = p.repeat;
        }

        if (t.playing)
        {
            const auto index = triggerIndexAt (t.ppq + n * ppqPerSample);

            if (index > lastTriggerIndex)
            {
                lastTriggerIndex = index;

                if (! p.repeat && nextRandom() < p.chance)
                    startVoice (p, bpm, false);
            }
        }

        float in[kMaxChannels] {};
        float wet[kMaxChannels] {};
        float presence = 0.0f;

        for (int ch = 0; ch < nch; ++ch)
            in[ch] = io[ch][n];

        for (auto& v : voices)
            renderVoice (v, in, wet, nch, p, bpm, presence);

        repeating = presence > 0.0f;

        smoothVolume    += smoothing * (volumeTarget - smoothVolume);
        smoothDryBase   += smoothing * (dryBaseTarget - smoothDryBase);
        smoothInsert    += smoothing * (insertTarget - smoothInsert);
        smoothFilterMix += smoothing * (filterTarget - smoothFilterMix);

        if ((n & 31) == 0)
        {
            const float blockSmoothing = std::min (1.0f, smoothing * 32.0f);
            smoothFreq  += blockSmoothing * (p.filterFreq - smoothFreq);
            smoothWidth += blockSmoothing * (p.filterWidth - smoothWidth);

            const double half = std::pow (2.0, smoothWidth * 0.5);
            const double nyquistLimit = 0.45 * sr;
            gHigh = (float) std::tan (kPi * std::clamp (smoothFreq / half, 10.0, nyquistLimit) / sr);
            gLow  = (float) std::tan (kPi * std::clamp (smoothFreq * half, 10.0, nyquistLimit) / sr);
        }

        const float dryGain = smoothDryBase * (1.0f - smoothInsert * presence);

        for (int ch = 0; ch < nch; ++ch)
        {
            float w = wet[ch];
            const float filtered = lowPass[(size_t) ch].tick (
                highPass[(size_t) ch].tick (w, gHigh, true), gLow, false);
            w += smoothFilterMix * (filtered - w);

            io[ch][n] = in[ch] * dryGain + w * smoothVolume;
        }
    }
}
} // namespace br
