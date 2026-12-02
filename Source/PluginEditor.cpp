#include "PluginEditor.h"

#include <cmath>

namespace
{
    const juce::Colour background { 0xff17181c };
    const juce::Colour panel      { 0xff22242a };
    const juce::Colour accent     { 0xffffa62b };
    const juce::Colour textColour { 0xffe8e6e1 };

    constexpr int kColumns = 5, kColumnWidth = 160, kHeader = 56, kMargin = 8;
    constexpr int kWidth = kColumns * kColumnWidth + kMargin, kHeight = 470;
    constexpr int kLabelHeight = 16, kKnobHeight = 70, kGap = 4;
    constexpr int kMaxTickSteps = 16; // acima disso, sem marcas (ficariam apertadas)
    const char* const columnTitles[kColumns] { "TEMPO", "GRID", "PITCH", "FILTRO", "SAÍDA" };

    // Temporário: mostra o tamanho real da janela e a escala da tela no canto.
    // Ponha false quando a janela estiver validada.
    constexpr bool kShowDiagnostics = true;
}

void SteppedLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height,
                                           float sliderPos, float startAngle, float endAngle,
                                           juce::Slider& slider)
{
    juce::LookAndFeel_V4::drawRotarySlider (g, x, y, width, height, sliderPos, startAngle, endAngle, slider);

    const double interval = slider.getInterval();

    if (interval <= 0.0)
        return; // knob contínuo: sem marcas

    const int steps = (int) std::lround ((slider.getMaximum() - slider.getMinimum()) / interval) + 1;

    if (steps < 2 || steps > kMaxTickSteps)
        return;

    const auto bounds = juce::Rectangle<int> (x, y, width, height).toFloat();
    const auto centre = bounds.getCentre();
    const float radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f - 4.0f;
    const int current = juce::jlimit (0, steps - 1, (int) std::lround (sliderPos * (float) (steps - 1)));

    for (int i = 0; i < steps; ++i)
    {
        const float angle = startAngle + (endAngle - startAngle) * (float) i / (float) (steps - 1);
        const auto inner = centre.getPointOnCircumference (radius + 1.0f, angle);
        const auto outer = centre.getPointOnCircumference (radius + 3.5f, angle);

        g.setColour (i == current ? accent : textColour.withAlpha (0.45f));
        g.drawLine (juce::Line<float> (inner, outer), i == current ? 2.2f : 1.2f);
    }
}

RepiqueEditor::RepiqueEditor (RepiqueProcessor& p)
    : AudioProcessorEditor (p), plugin (p)
{
    lookAndFeel.setColour (juce::Slider::rotarySliderFillColourId, accent);
    lookAndFeel.setColour (juce::Slider::thumbColourId, textColour);
    lookAndFeel.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    lookAndFeel.setColour (juce::Slider::textBoxTextColourId, textColour);
    lookAndFeel.setColour (juce::Label::textColourId, textColour);
    lookAndFeel.setColour (juce::TextButton::buttonColourId, background);
    lookAndFeel.setColour (juce::TextButton::buttonOnColourId, accent);
    lookAndFeel.setColour (juce::TextButton::textColourOnId, background);
    lookAndFeel.setColour (juce::TextButton::textColourOffId, textColour);
    setLookAndFeel (&lookAndFeel);

    addAndMakeVisible (content);
    content.setBounds (0, 0, kWidth, kHeight);

    addKnob   (0, "interval", "Interval");
    addKnob   (0, "offset", "Offset");
    addKnob   (0, "gate", "Gate");
    addKnob   (0, "chance", "Chance");

    addKnob   (1, "grid", "Grid");
    addToggle (1, "notriplets", "No Triplets");
    addKnob   (1, "variation", "Variation");
    addKnob   (1, "varmode", "Variation Mode");
    addToggle (1, "repeat", "REPEAT");

    addKnob   (2, "pitch", "Pitch");
    addKnob   (2, "pitchdecay", "Pitch Decay");

    addToggle (3, "filteron", "Filtro ligado");
    addKnob   (3, "filterfreq", "Frequência");
    addKnob   (3, "filterwidth", "Largura");

    addKnob   (4, "mode", "Mix Mode");
    addKnob   (4, "volume", "Volume");
    addKnob   (4, "decay", "Decay");

    layoutContent();

    // Janela redimensionável, sempre na proporção do desenho
    setResizeLimits (kWidth / 2, kHeight / 2, kWidth * 2, kHeight * 2);
    getConstrainer()->setFixedAspectRatio ((double) kWidth / (double) kHeight);
    setResizable (true, true);
    setSize (kWidth, kHeight);

    startTimerHz (30);
}

RepiqueEditor::~RepiqueEditor()
{
    setLookAndFeel (nullptr);
}

void RepiqueEditor::addLabel (Control& c, const char* title)
{
    c.label = std::make_unique<juce::Label>();
    c.label->setText (juce::String::fromUTF8 (title), juce::dontSendNotification);
    c.label->setJustificationType (juce::Justification::centred);
    content.addAndMakeVisible (*c.label);
}

void RepiqueEditor::addKnob (int column, const char* id, const char* title)
{
    Control c;
    c.column = column;
    c.height = kKnobHeight;
    addLabel (c, title);

    auto slider = std::make_unique<juce::Slider> (juce::Slider::RotaryHorizontalVerticalDrag,
                                                  juce::Slider::TextBoxBelow);
    slider->setTextBoxStyle (juce::Slider::TextBoxBelow, false, 100, 18);
    content.addAndMakeVisible (*slider);
    c.slider = std::make_unique<State::SliderAttachment> (plugin.apvts, id, *slider);
    c.component = std::move (slider);
    controls.push_back (std::move (c));
}

void RepiqueEditor::addToggle (int column, const char* id, const char* title)
{
    Control c;
    c.column = column;
    c.height = juce::String (id) == "repeat" ? 52 : 28;

    auto button = std::make_unique<juce::TextButton> (juce::String::fromUTF8 (title));
    button->setClickingTogglesState (true);
    content.addAndMakeVisible (*button);
    c.button = std::make_unique<State::ButtonAttachment> (plugin.apvts, id, *button);
    c.component = std::move (button);
    controls.push_back (std::move (c));
}

void RepiqueEditor::paintContent (juce::Graphics& g)
{
    g.fillAll (background);

    g.setColour (textColour);
    g.setFont (juce::Font (juce::FontOptions (26.0f, juce::Font::bold)));
    g.drawText ("REPIQUE", 20, 0, 200, kHeader, juce::Justification::centredLeft);

    // LED aceso enquanto há repetição soando
    g.setColour (ledOn ? accent : panel.brighter (0.2f));
    g.fillEllipse ((float) kWidth - 36.0f, 20.0f, 16.0f, 16.0f);

    g.setFont (juce::Font (juce::FontOptions (14.0f, juce::Font::bold)));

    for (int i = 0; i < kColumns; ++i)
    {
        const juce::Rectangle<int> area (kMargin + i * kColumnWidth, kHeader,
                                         kColumnWidth - kMargin, kHeight - kHeader - kMargin);
        g.setColour (panel);
        g.fillRoundedRectangle (area.toFloat(), 6.0f);
        g.setColour (accent);
        g.drawText (juce::String::fromUTF8 (columnTitles[i]), area.withHeight (28),
                    juce::Justification::centred);
    }
}

void RepiqueEditor::paint (juce::Graphics& g)
{
    // Fundo nas bordas, caso a janela não tenha a proporção do desenho
    g.fillAll (background);

    if (kShowDiagnostics)
    {
        const auto* display = juce::Desktop::getInstance().getDisplays().getDisplayForRect (getScreenBounds());
        const double displayScale = display != nullptr ? display->scale : 1.0;

        g.setColour (juce::Colours::yellow);
        g.setFont (juce::Font (juce::FontOptions (11.0f)));
        g.drawText ("janela " + juce::String (getWidth()) + "x" + juce::String (getHeight())
                        + "  escala da tela " + juce::String (displayScale, 2)
                        + "  fator do desenho " + juce::String (contentScale, 2),
                    8, getHeight() - 18, getWidth() - 16, 14, juce::Justification::centredLeft);
    }
}

void RepiqueEditor::layoutContent()
{
    int y[kColumns];

    for (auto& value : y)
        value = kHeader + 32;

    for (auto& c : controls)
    {
        const int x = kMargin + c.column * kColumnWidth + 10;
        const int width = kColumnWidth - kMargin - 20;
        auto& top = y[c.column];

        if (c.label != nullptr)
        {
            c.label->setBounds (x, top, width, kLabelHeight);
            top += kLabelHeight;
        }

        c.component->setBounds (x, top, width, c.height);
        top += c.height + kGap;
    }
}

void RepiqueEditor::resized()
{
    // O bloco tem sempre kWidth x kHeight (posição 0,0); só a transformação muda
    contentScale = juce::jmin ((float) getWidth() / (float) kWidth,
                               (float) getHeight() / (float) kHeight);

    const float offsetX = ((float) getWidth()  - (float) kWidth  * contentScale) * 0.5f;
    const float offsetY = ((float) getHeight() - (float) kHeight * contentScale) * 0.5f;

    content.setTransform (juce::AffineTransform::scale (contentScale).translated (offsetX, offsetY));
    repaint();
}

void RepiqueEditor::timerCallback()
{
    const bool now = plugin.repeatingNow.load (std::memory_order_relaxed);

    if (now != ledOn)
    {
        ledOn = now;
        content.repaint (kWidth - 40, 16, 24, 24);
    }
}
