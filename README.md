# Repique

Efeito de repetição rítmica sincronizado ao andamento, inspirado no Beat Repeat do Ableton Live.
Formatos: **VST3**, **CLAP**, Standalone (e AU no macOS). C++17 + JUCE 8.

> Estado: o motor DSP está compilado e testado. A camada JUCE (plugin e interface)
> ainda não foi compilada; o primeiro build pode pedir ajustes.

## Compilar no Windows
1. Instale o Visual Studio com a carga "Desenvolvimento para desktop com C++", o CMake (3.22+) e o Git.
2. Na pasta do projeto:

```
cmake -B build
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

O primeiro `cmake` baixa o JUCE e o clap-juce-extensions (precisa de internet e demora).

## Compilar no macOS
Instale o Xcode, o CMake e o Git:

```
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

## Instalar
Os binários ficam em `build/Repique_artefacts/Release/` (pastas `VST3`, `CLAP`, `Standalone`).

| Formato | Windows | macOS |
|---|---|---|
| VST3 | `C:\Program Files\Common Files\VST3\` | `~/Library/Audio/Plug-Ins/VST3/` |
| CLAP | `C:\Program Files\Common Files\CLAP\` | `~/Library/Audio/Plug-Ins/CLAP/` |

Copie a pasta/arquivo `Repique.vst3` e o `Repique.clap`, depois peça para a DAW reescanear.
O Ableton Live carrega VST3, mas não CLAP; teste o CLAP em Bitwig ou Reaper.

## Sem instalar compilador
Suba o projeto para um repositório no GitHub. O workflow `.github/workflows/build.yml`
compila para Windows e macOS e deixa os binários em *Actions > execução > Artifacts*.
Os binários de macOS não são assinados nem notarizados.

## Só os testes do motor (sem baixar o JUCE)
```
cmake -B build-test -DREPIQUE_BUILD_PLUGIN=OFF
cmake --build build-test --config Release
ctest --test-dir build-test -C Release --output-on-failure
```

## Controles
| Controle | Função |
|---|---|
| Interval | De quanto em quanto tempo captura material novo (1/32 a 4 compassos) |
| Offset | Atrasa o disparo, em semicolcheias |
| Chance | Probabilidade de cada disparo acontecer |
| Gate | Duração total do episódio (captura + repetições), em semicolcheias |
| Grid / No Triplets | Tamanho da fatia repetida |
| Variation / Mode | Sorteia o Grid: por disparo, a cada 1/4, 1/8, 1/16 ou a cada repetição (Auto) |
| Repeat | Captura agora e repete até desligar (automatizável / mapeável em MIDI pela DAW) |
| Pitch / Pitch Decay | Transpõe para baixo por reamostragem; as fatias se alongam |
| Filtro | Passa-altas + passa-baixas definidos por centro e largura (só no sinal repetido) |
| Mix Mode | Mix: soma. Insert: corta o original durante as repetições. Gate: só repetições |
| Volume / Decay | Nível das repetições e queda a cada repetição |

A primeira fatia é a captura: o original passa normalmente. Por isso, `Gate <= Grid` não produz efeito.

## Estrutura
```
Source/dsp/RepeatEngine.*   motor de áudio, sem dependências
Source/PluginProcessor.*    parâmetros, sincronismo com a DAW, estado
Source/PluginEditor.*       interface
Tests/EngineTests.cpp       testes automatizados do motor
```

## Escolhas próprias e limitações
- Faixas numéricas (Gate, Pitch, filtro, volume), curvas de Decay e Variation são escolhas deste
  projeto. Não é uma cópia amostra a amostra do original.
- Os disparos são contados a partir do início do projeto. Com mudanças de fórmula de compasso no
  meio da música, os intervalos em compassos podem desalinhar.
- Pitch usa interpolação linear.
- O Standalone usa um relógio fixo de 120 BPM (cuidado com microfonia).
- `REPIQUE_CLAP_TAG` aponta para `main`. Após o primeiro build que funcionar, fixe o hash do commit.

## Licenças
O JUCE tem licença dupla: AGPLv3 ou licença comercial. Para distribuir o plugin com código
fechado pode ser necessária a comercial; leia o `LICENSE.md` do JUCE antes de distribuir.
O clap-juce-extensions é MIT (projeto não oficial).
"Ableton", "Live" e "Beat Repeat" pertencem aos respectivos donos; não use esses nomes no produto.
