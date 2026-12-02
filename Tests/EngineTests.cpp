#include "../Source/dsp/RepeatEngine.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <vector>

using namespace br;

static int failures = 0;
#define CHECK(cond) do { if (! (cond)) { ++failures; std::printf ("  FALHOU linha %d: %s\n", __LINE__, #cond); } } while (0)

// 48 kHz a 120 BPM: semínima = 24000 amostras, 1/16 = 6000, compasso 4/4 = 96000
constexpr double kSr = 48000.0;
constexpr int k16th = 6000, kBar = 96000;

static float source (long long n) // sinal que não se repete dentro do teste
{
    return 0.4f * (float) std::sin ((double) n * 0.013 + (double) n * (double) n * 1.0e-7);
}

struct Render
{
    std::vector<float> in, out, outRight;
};

static Render render (Params p, int total, int blockSize = 512, bool playing = true,
                      std::uint32_t seed = 1234,
                      std::function<void (int, Params&)> automate = {})
{
    RepeatEngine e;
    e.prepare (kSr, 2);
    e.setSeed (seed);
    Render r;

    for (int pos = 0; pos < total; pos += blockSize)
    {
        const int n = std::min (blockSize, total - pos);
        std::vector<float> l ((size_t) n), rr ((size_t) n);

        for (int i = 0; i < n; ++i)
        {
            l[(size_t) i] = source (pos + i);
            rr[(size_t) i] = -l[(size_t) i];
            r.in.push_back (l[(size_t) i]);
        }

        if (automate) automate (pos, p);

        Transport t;
        t.playing = playing;
        t.bpm = 120.0;
        t.ppq = pos * 120.0 / (60.0 * kSr);
        float* io[2] { l.data(), rr.data() };
        e.process (io, 2, n, p, t);
        r.out.insert (r.out.end(), l.begin(), l.end());
        r.outRight.insert (r.outRight.end(), rr.begin(), rr.end());
    }

    return r;
}

static bool near (float a, float b, float tol = 1.0e-5f) { return std::abs (a - b) <= tol; }

// compara out[from..to) com um sinal esperado
static bool matches (const Render& r, int from, int to, std::function<float (int)> expected)
{
    for (int i = from; i < to; ++i)
        if (! near (r.out[(size_t) i], expected (i)))
        {
            std::printf ("  diferença na amostra %d: %f != %f\n", i, r.out[(size_t) i], expected (i));
            return false;
        }
    return true;
}

int main()
{
    auto dry = [] (int i) { return source (i); };
    auto silence = [] (int) { return 0.0f; };
    constexpr int fade = 96;

    std::puts ("Insert: captura passa limpa, depois repete o 1o 1/16 até o fim do gate");
    {
        Params p; // 1 compasso, gate 4/16, grid 1/16
        auto r = render (p, kBar * 2);
        CHECK (matches (r, 0, k16th, dry));
        for (int rep = 1; rep < 4; ++rep)
        {
            const int start = rep * k16th;
            CHECK (matches (r, start + fade, start + k16th - fade, [&] (int i) { return source (i - start); }));
        }
        CHECK (matches (r, 4 * k16th, kBar + k16th, dry));
        // o segundo compasso captura material novo
        CHECK (matches (r, kBar + k16th + fade, kBar + 2 * k16th - fade,
                        [] (int i) { return source (i - k16th); }));
        for (size_t i = 0; i < r.out.size(); ++i)
            if (! near (r.out[i], -r.outRight[i])) { CHECK (false); break; }
    }

    std::puts ("Offset desloca o disparo");
    {
        Params p; p.offset = 8;
        auto r = render (p, kBar);
        CHECK (matches (r, 0, 9 * k16th, dry));
        CHECK (matches (r, 9 * k16th + fade, 10 * k16th - fade, [] (int i) { return source (i - k16th); }));
    }

    std::puts ("Chance 0 nunca dispara; Gate <= Grid não faz nada");
    {
        Params p; p.chance = 0.0f;
        CHECK (matches (render (p, kBar * 4), 0, kBar * 4, dry));
        Params q; q.gate = 1;
        CHECK (matches (render (q, kBar), 0, kBar, dry));
    }

    std::puts ("Chance 50% dispara em parte dos compassos");
    {
        Params p; p.chance = 0.5f; p.interval = 3; p.gate = 3;
        auto r = render (p, 24000 * 200);
        int hits = 0;
        for (int b = 0; b < 200; ++b)
            hits += near (r.out[(size_t) (b * 24000 + k16th + 1000)], source (b * 24000 + k16th + 1000)) ? 0 : 1;
        CHECK (hits > 70 && hits < 130);
    }

    std::puts ("Modos Mix e Gate");
    {
        Params p; p.mode = OutputMode::Mix;
        auto r = render (p, kBar);
        CHECK (matches (r, k16th + fade, 2 * k16th - fade,
                        [] (int i) { return source (i) + source (i - k16th); }));
        p.mode = OutputMode::Gate;
        auto g = render (p, kBar);
        CHECK (matches (g, 0, k16th, silence));
        CHECK (matches (g, k16th + fade, 2 * k16th - fade, [] (int i) { return source (i - k16th); }));
        CHECK (matches (g, 4 * k16th, kBar, silence));
    }

    std::puts ("Pitch de 12 semitons: metade da velocidade, fatia com o dobro da duração");
    {
        Params p; p.pitch = 12.0f; p.mode = OutputMode::Gate; p.gate = 8;
        auto r = render (p, kBar);
        CHECK (matches (r, k16th + 192, 3 * k16th - 192, [] (int i)
        {
            const int k = i - k16th;
            return k % 2 == 0 ? source (k / 2) : 0.5f * (source (k / 2) + source (k / 2 + 1));
        }));
    }

    std::puts ("Decay reduz cada repetição");
    {
        Params p; p.decay = 1.0f; p.mode = OutputMode::Gate;
        auto r = render (p, kBar);
        CHECK (matches (r, 2 * k16th + fade, 3 * k16th - fade,
                        [] (int i) { return 0.4f * source (i - 2 * k16th); }));
    }

    std::puts ("Botão Repeat funciona com transporte parado e solta limpo");
    {
        Params p; p.mode = OutputMode::Insert;
        auto r = render (p, kBar, 500, false, 1, [] (int pos, Params& q) { q.repeat = pos >= 10000 && pos < 60000; });
        CHECK (matches (r, 0, 10000 + k16th, dry));
        CHECK (matches (r, 10000 + 7 * k16th + fade, 10000 + 8 * k16th - fade,
                        [] (int i) { return source (10000 + (i - 10000) % k16th); }));
        CHECK (matches (r, 60000 + fade + 1, kBar, dry));
    }

    std::puts ("Resultado independe do tamanho do bloco");
    {
        Params p; p.interval = 3; p.gate = 6; p.variation = 8; p.variationMode = VariationMode::Auto;
        p.pitch = 3.0f; p.pitchDecay = 0.3f; p.filterOn = true;
        auto a = render (p, kBar * 2, 64);
        auto b = render (p, kBar * 2, 1024);
        // o filtro atualiza coeficientes por bloco, mas com parâmetros fixos o resultado é igual
        CHECK (matches (a, 0, kBar * 2, [&] (int i) { return b.out[(size_t) i]; }));
    }

    std::puts ("Estresse: parâmetros aleatórios, saída finita e limitada");
    {
        std::uint32_t s = 99;
        auto rnd = [&s] (int m) { s = s * 1664525u + 1013904223u; return (int) ((s >> 8) % (std::uint32_t) m); };
        for (auto mode : { OutputMode::Mix, OutputMode::Insert, OutputMode::Gate })
        {
            Params p; p.mode = mode;
            auto r = render (p, kBar * 40, 173, true, 7, [&] (int, Params& q)
            {
                if (rnd (20) != 0) return;
                q.interval = rnd (8); q.offset = rnd (16); q.gate = 1 + rnd (64);
                q.grid = rnd (kNumGrids); q.variation = rnd (11);
                q.variationMode = (VariationMode) rnd (5); q.noTriplets = rnd (2) == 1;
                q.repeat = rnd (4) == 0; q.pitch = (float) rnd (13); q.pitchDecay = (float) rnd (101) / 100.0f;
                q.filterOn = rnd (2) == 1; q.filterFreq = 50.0f + (float) rnd (17000);
                q.filterWidth = 0.5f + (float) rnd (85) / 10.0f; q.decay = (float) rnd (101) / 100.0f;
            });
            bool ok = true;
            for (float v : r.out) ok = ok && std::isfinite (v) && std::abs (v) < 3.0f;
            CHECK (ok);
        }
    }

    std::printf (failures == 0 ? "\nTodos os testes passaram.\n" : "\n%d verificação(ões) falharam.\n", failures);
    return failures == 0 ? 0 : 1;
}
