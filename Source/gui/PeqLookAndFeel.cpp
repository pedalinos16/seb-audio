#include "PeqLookAndFeel.h"
#include <typeinfo>

namespace peq::ui {
juce::Colour colours::band(int i) {
    static const juce::uint32 pal[] = { 0xff5ab8ff, 0xffffb44d, 0xff7ee081, 0xffff6f91, 0xffb48cff, 0xff4fe0d0,
                                        0xffffe066, 0xffff8a5c, 0xff8fa8ff, 0xffd98cff, 0xff6fd3ff, 0xffc4e85a };
    const auto c = juce::Colour(pal[i % 12]);
    return i < 12 ? c : c.withRotatedHue(0.04f).darker(0.1f);
}

void drawGraphBackground(juce::Graphics& g, juce::Rectangle<float> r, float corner) {
    g.setGradientFill(juce::ColourGradient(colours::bg.brighter(0.06f), 0, r.getY(), colours::bg.darker(0.25f), 0, r.getBottom(), false));
    g.fillRoundedRectangle(r, corner);
    // inner shadow at the top edge + thin border
    g.setGradientFill(juce::ColourGradient(juce::Colours::black.withAlpha(0.35f), 0, r.getY(), juce::Colours::transparentBlack, 0, r.getY() + 10, false));
    g.fillRoundedRectangle(r.withHeight(10), corner);
    g.setColour(juce::Colours::black.withAlpha(0.6f)); g.drawRoundedRectangle(r.reduced(0.5f), corner, 1.0f);
    g.setColour(juce::Colours::white.withAlpha(0.04f)); g.drawHorizontalLine(int(r.getBottom()) , r.getX() + corner, r.getRight() - corner);
}

static const juce::Image& grain() {
    static juce::Image img = [] {
        juce::Image im(juce::Image::ARGB, 128, 128, true); juce::Random r(7);
        for (int y = 0; y < 128; ++y) for (int x = 0; x < 128; ++x) {
            const float v = r.nextFloat();
            im.setPixelAt(x, y, (v > 0.5f ? juce::Colours::white : juce::Colours::black).withAlpha(0.025f + 0.02f * std::abs(v - 0.5f)));
        }
        return im;
    }();
    return img;
}

void drawPluginBackground(juce::Graphics& g, juce::Rectangle<int> a) {
    const auto r = a.toFloat();
    g.setGradientFill(juce::ColourGradient(juce::Colour(0xff1d2027), r.getCentreX(), r.getY(), juce::Colour(0xff0e1014), r.getCentreX(), r.getBottom(), false));
    g.fillRect(r);
    juce::ColourGradient light(juce::Colours::white.withAlpha(0.05f), r.getCentreX(), r.getY(), juce::Colours::transparentWhite, r.getCentreX(), r.getY() + r.getHeight() * 0.6f, true);
    g.setGradientFill(light); g.fillRect(r);
    g.setTiledImageFill(grain(), 0, 0, 1.0f); g.fillRect(r);
    juce::ColourGradient vig(juce::Colours::transparentBlack, r.getCentreX(), r.getCentreY(), juce::Colours::black.withAlpha(0.35f), r.getX(), r.getY(), true);
    g.setGradientFill(vig); g.fillRect(r);
}

void drawHeader(juce::Graphics& g, juce::Rectangle<int> a, const juce::String& product, juce::Colour sig) {
    const auto r = a.toFloat();
    g.setGradientFill(juce::ColourGradient(juce::Colour(0xff262a33), 0, r.getY(), juce::Colour(0xff181b21), 0, r.getBottom(), false));
    g.fillRect(r);
    g.setColour(juce::Colours::white.withAlpha(0.06f)); g.drawHorizontalLine(int(r.getY()), r.getX(), r.getRight());
    g.setColour(juce::Colours::black.withAlpha(0.7f)); g.drawHorizontalLine(int(r.getBottom()) - 1, r.getX(), r.getRight());
    // wordmark
    auto t = r.reduced(14, 0);
    auto logo = t.removeFromLeft(112);
    const float cy = logo.getCentreY();
    g.setColour(colours::gridText.brighter(0.45f));
    g.setFont(juce::FontOptions(13.0f, juce::Font::bold).withKerningFactor(0.24f));
    g.drawText("SEB AUDIO", logo, juce::Justification::centredLeft);
    g.setColour(juce::Colours::white.withAlpha(0.08f)); g.drawVerticalLine(int(logo.getRight()) - 6, cy - 13, cy + 13);
    g.setFont(juce::FontOptions(24.0f, juce::Font::bold).withKerningFactor(0.02f));
    const auto pr = t.removeFromLeft(160);
    g.setColour(sig.withAlpha(0.35f)); g.drawText(product, pr.translated(0, 1), juce::Justification::centredLeft);   // soft glow
    g.setGradientFill(juce::ColourGradient(sig.brighter(0.5f), 0, pr.getY() + 8, sig, 0, pr.getBottom() - 8, false));
    g.drawText(product, pr, juce::Justification::centredLeft);
}

void drawPanel(juce::Graphics& g, juce::Rectangle<float> r, float corner) {
    juce::DropShadow(juce::Colours::black.withAlpha(0.45f), 10, { 0, 3 }).drawForRectangle(g, r.toNearestInt());
    g.setGradientFill(juce::ColourGradient(juce::Colour(0xff252931), 0, r.getY(), juce::Colour(0xff1a1d23), 0, r.getBottom(), false));
    g.fillRoundedRectangle(r, corner);
    g.setColour(juce::Colours::white.withAlpha(0.07f)); g.drawRoundedRectangle(r.reduced(0.5f), corner, 1.0f);
    g.setColour(juce::Colours::white.withAlpha(0.05f)); g.drawHorizontalLine(int(r.getY() + 1), r.getX() + corner, r.getRight() - corner);
}

void strokeGlow(juce::Graphics& g, const juce::Path& p, juce::Colour c, float w) {
    for (auto [mul, a] : { std::pair { 6.0f, 0.06f }, std::pair { 3.5f, 0.10f }, std::pair { 2.0f, 0.18f } })
        { g.setColour(c.withAlpha(a)); g.strokePath(p, juce::PathStrokeType(w * mul, juce::PathStrokeType::curved, juce::PathStrokeType::rounded)); }
    g.setColour(c); g.strokePath(p, juce::PathStrokeType(w, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void drawLedMeter(juce::Graphics& g, juce::Rectangle<float> r, float db, float peakDb, float minDb, bool fromTop, juce::Colour lit) {
    g.setColour(juce::Colours::black.withAlpha(0.5f)); g.fillRoundedRectangle(r, 2);
    const float seg = 3.0f, gap = 1.0f; const int n = std::max(1, int((r.getHeight() - 2) / (seg + gap)));
    const float t = juce::jlimit(0.0f, 1.0f, fromTop ? -db / -minDb : (db - minDb) / -minDb);
    const float tp = juce::jlimit(0.0f, 1.0f, fromTop ? -peakDb / -minDb : (peakDb - minDb) / -minDb);
    for (int i = 0; i < n; ++i) {
        const float frac = (i + 0.5f) / n;   // 0 = bottom (or top for fromTop)
        const float y = fromTop ? r.getY() + 1 + i * (seg + gap) : r.getBottom() - 1 - (i + 1) * (seg + gap) + gap;
        const float levelDb = minDb * (1.0f - frac);
        juce::Colour c = fromTop ? colours::reduction : (levelDb > -1.0f ? colours::reduction : levelDb > -9.0f ? juce::Colour(0xffffc94d) : lit);
        const bool on = frac <= t;
        g.setColour(on ? c : c.withAlpha(0.10f));
        g.fillRect(r.getX() + 1, y, r.getWidth() - 2, seg);
    }
    if (tp > 0.01f) {
        const float y = fromTop ? r.getY() + 1 + tp * (r.getHeight() - 2) : r.getBottom() - 1 - tp * (r.getHeight() - 2);
        g.setColour(juce::Colours::white.withAlpha(0.9f)); g.fillRect(r.getX() + 1, y - 1, r.getWidth() - 2, 2.0f);
    }
}

void drawIcon(juce::Graphics& g, Icon icon, juce::Rectangle<float> r, juce::Colour c) {
    r = r.withSizeKeepingCentre(std::min(r.getWidth(), r.getHeight()), std::min(r.getWidth(), r.getHeight())).reduced(2);
    g.setColour(c); juce::Path p; const float s = r.getWidth(), x = r.getX(), y = r.getY();
    const juce::PathStrokeType st(1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
    switch (icon) {
    case Icon::Undo: case Icon::Redo: {
        const bool undo = icon == Icon::Undo;
        p.addCentredArc(x + s * 0.5f, y + s * 0.58f, s * 0.32f, s * 0.28f, 0, undo ? -2.2f : 2.2f, undo ? 1.6f : -1.6f, true);
        g.strokePath(p, st);
        const float ax = undo ? x + s * 0.2f : x + s * 0.8f, ay = y + s * 0.38f; juce::Path h;
        h.addTriangle(ax, ay - s * 0.16f, ax, ay + s * 0.16f, undo ? ax - s * 0.18f : ax + s * 0.18f, ay); g.fillPath(h); break;
    }
    case Icon::Power:
        p.addCentredArc(x + s / 2, y + s / 2 + 1, s * 0.36f, s * 0.36f, 0, 0.6f, 2 * juce::MathConstants<float>::pi - 0.6f, true);
        p.startNewSubPath(x + s / 2, y + s * 0.08f); p.lineTo(x + s / 2, y + s * 0.5f); g.strokePath(p, st); break;
    case Icon::Headphones:
        p.addCentredArc(x + s / 2, y + s * 0.6f, s * 0.38f, s * 0.42f, 0, -1.6f, 1.6f, true); g.strokePath(p, st);
        g.fillRoundedRectangle(x + s * 0.06f, y + s * 0.55f, s * 0.2f, s * 0.36f, 2); g.fillRoundedRectangle(x + s * 0.74f, y + s * 0.55f, s * 0.2f, s * 0.36f, 2); break;
    case Icon::Gear:
        g.drawEllipse(r.reduced(s * 0.28f), 1.8f);
        for (int k = 0; k < 8; ++k) { const float a = k * juce::MathConstants<float>::pi / 4; p.startNewSubPath(x + s / 2 + std::cos(a) * s * 0.3f, y + s / 2 + std::sin(a) * s * 0.3f);
            p.lineTo(x + s / 2 + std::cos(a) * s * 0.46f, y + s / 2 + std::sin(a) * s * 0.46f); }
        g.strokePath(p, juce::PathStrokeType(2.2f)); break;
    case Icon::Help:
        g.drawEllipse(r.reduced(s * 0.06f), 1.6f);
        g.setFont(juce::FontOptions(s * 0.62f, juce::Font::bold));
        g.drawText("?", r.translated(0, s * 0.02f), juce::Justification::centred); break;
    }
}

void IconButton::paintButton(juce::Graphics& g, bool over, bool down) {
    const auto r = getLocalBounds().toFloat().reduced(1);
    if (getToggleState()) { g.setColour(onColour.withAlpha(0.18f)); g.fillRoundedRectangle(r, 5); }
    else if (over) { g.setColour(juce::Colours::white.withAlpha(0.06f)); g.fillRoundedRectangle(r, 5); }
    const auto c = !isEnabled() ? colours::gridText.withAlpha(0.4f) : getToggleState() ? onColour : (over || down ? colours::curve : colours::gridText.brighter(0.3f));
    drawIcon(g, icon, r.reduced(3), c);
}

// ---------------------------------------------------------------- hover help
namespace help {
static std::unique_ptr<juce::PropertiesFile> openSettings() {
    juce::PropertiesFile::Options o;
    o.applicationName = "Settings"; o.folderName = "Seb Audio"; o.filenameSuffix = ".settings";
    o.osxLibrarySubFolder = "Application Support"; o.storageFormat = juce::PropertiesFile::storeAsXML;
    return std::make_unique<juce::PropertiesFile>(o);
}
static int& cached() { static int v = -1; return v; }   // message thread only
bool enabled() {
    if (cached() < 0) cached() = openSettings()->getBoolValue("showHelp", true) ? 1 : 0;
    return cached() == 1;
}
void setEnabled(bool on) {
    cached() = on ? 1 : 0;
    auto f = openSettings(); f->setValue("showHelp", on); f->saveIfNeeded();
}
} // namespace help

juce::String HelpTooltipWindow::getTipFor(juce::Component& c) {
    if (!help::enabled()) return {};
    auto tip = juce::TooltipWindow::getTipFor(c);
    // the shared knob line, also for knobs without their own text (the text box of a slider counts as the slider)
    juce::Component* k = &c;
    if (dynamic_cast<juce::Slider*>(k) == nullptr && k->getParentComponent() != nullptr) k = k->getParentComponent();
    if (auto* sl = dynamic_cast<juce::Slider*>(k); sl != nullptr && bool(sl->getProperties()["saKnob"])) {
        if (tip.isEmpty()) tip = sl->getProperties()["saName"].toString();
        tip << (tip.isEmpty() ? "" : "\n") << (sl->getTextBoxPosition() == juce::Slider::NoTextBox ? "Double-click or Alt+click: default  |  Shift+drag: fine"
                                                                                                   : "Double-click: type a value  |  Alt+click: default  |  Shift+drag: fine");
    }
    return tip;
}

namespace {
// velocity mode while Shift is held = fine adjustment (JUCE switches modes per drag event)
constexpr double kFineSensitivity = 0.12;
// double-click opens the value editor also on plain juce::Sliders (the plug-ins' Knob classes do it themselves;
// a second showTextBox() on an open editor does nothing)
struct TypeOnDoubleClick : juce::MouseListener {
    void mouseDoubleClick(const juce::MouseEvent& e) override {
        if (auto* s = dynamic_cast<juce::Slider*>(e.eventComponent); s != nullptr && s->isEnabled() && s->isTextBoxEditable()
            && s->getTextBoxPosition() != juce::Slider::NoTextBox) s->showTextBox();
    }
};
TypeOnDoubleClick& typer() { static TypeOnDoubleClick t; return t; }
}

void polishKnob(juce::Slider& s, const juce::RangedAudioParameter* p, double def) {
    if (p != nullptr) { def = double(p->convertFrom0to1(p->getDefaultValue())); s.getProperties().set("saName", p->getName(64)); }
    // Alt+click = default (the reset value must be on for it); sliders without a value box cannot be typed into, there
    // double-click resets too. A plain juce::Slider with a value box would reset on double-click instead of typing: reset
    // off there (subclasses - the Knob classes, ValueSlider - type on double-click themselves).
    const bool plainWithBox = typeid(s) == typeid(juce::Slider) && s.getTextBoxPosition() != juce::Slider::NoTextBox;
    s.setDoubleClickReturnValue(!plainWithBox, def, juce::ModifierKeys::altModifier);
    if (!bool(s.getProperties()["saTyper"])) { s.addMouseListener(&typer(), false); s.getProperties().set("saTyper", true); }
    s.setVelocityModeParameters(kFineSensitivity, 1, 0.0, true, juce::ModifierKeys::shiftModifier);
    s.setScrollWheelEnabled(true);
    s.getProperties().set("saKnob", true);
}

std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachKnob(juce::AudioProcessorValueTreeState& st, const juce::String& id, juce::Slider& s) {
    auto a = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(st, id, s);
    polishKnob(s, dynamic_cast<juce::RangedAudioParameter*>(st.getParameter(id)));
    return a;
}

static juce::TextLayout tooltipLayout(const juce::String& text) {
    juce::AttributedString s;
    s.setJustification(juce::Justification::topLeft);
    s.append(text, juce::FontOptions(12.0f), colours::curve);
    juce::TextLayout tl; tl.createLayoutWithBalancedLineLengths(s, 280.0f);
    return tl;
}

juce::Rectangle<int> PeqLookAndFeel::getTooltipBounds(const juce::String& text, juce::Point<int> pos, juce::Rectangle<int> parent) {
    const auto tl = tooltipLayout(text);
    const int w = int(std::ceil(tl.getWidth())) + 20, h = int(std::ceil(tl.getHeight())) + 14;
    // beside and below the pointer, so the control under the mouse stays visible; flip at the edges
    int x = pos.x + 16, y = pos.y + 22;
    if (x + w > parent.getRight()) x = pos.x - 12 - w;
    if (y + h > parent.getBottom()) y = pos.y - 14 - h;
    return juce::Rectangle<int>(x, y, w, h).constrainedWithin(parent);
}

void PeqLookAndFeel::drawTooltip(juce::Graphics& g, const juce::String& text, int w, int h) {
    const auto r = juce::Rectangle<float>(0, 0, float(w), float(h));
    g.setColour(juce::Colour(0xf0181b21)); g.fillRoundedRectangle(r, 6.0f);
    g.setColour(signature.withAlpha(0.55f)); g.drawRoundedRectangle(r.reduced(0.5f), 6.0f, 1.0f);
    tooltipLayout(text).draw(g, r.reduced(10.0f, 7.0f));
}

PeqLookAndFeel::PeqLookAndFeel() {
    setColour(juce::ResizableWindow::backgroundColourId, colours::bg);
    setColour(juce::ComboBox::backgroundColourId, colours::panel);
    setColour(juce::ComboBox::outlineColourId, colours::grid);
    setColour(juce::ComboBox::textColourId, colours::curve);
    setColour(juce::PopupMenu::backgroundColourId, juce::Colour(0xff1f232a));
    setColour(juce::PopupMenu::highlightedBackgroundColourId, colours::accent.withAlpha(0.35f));
    setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour(juce::Slider::rotarySliderFillColourId, colours::accent);
    setColour(juce::TextButton::buttonColourId, colours::panel);
    setColour(juce::TextButton::buttonOnColourId, colours::accent.withAlpha(0.6f));
    setColour(juce::TextButton::textColourOffId, colours::curve.withAlpha(0.85f));
    setColour(juce::TextButton::textColourOnId, juce::Colours::white);
}

juce::Font PeqLookAndFeel::getTextButtonFont(juce::TextButton&, int h) { return juce::FontOptions(std::min(13.0f, h * 0.55f), juce::Font::bold).withKerningFactor(0.04f); }
juce::Font PeqLookAndFeel::getComboBoxFont(juce::ComboBox&) { return juce::FontOptions(12.5f); }
juce::Font PeqLookAndFeel::getLabelFont(juce::Label& l) { return l.getFont(); }

void PeqLookAndFeel::drawButtonBackground(juce::Graphics& g, juce::Button& b, const juce::Colour& bgc, bool over, bool down) {
    auto r = b.getLocalBounds().toFloat().reduced(0.5f);
    const bool on = b.getToggleState();
    const auto onCol = b.findColour(juce::TextButton::buttonOnColourId).withAlpha(1.0f);
    const float cr = 5.0f;
    juce::Path shape; shape.addRoundedRectangle(r.getX(), r.getY(), r.getWidth(), r.getHeight(), cr, cr,
        !b.isConnectedOnLeft() && !b.isConnectedOnTop(), !b.isConnectedOnRight() && !b.isConnectedOnTop(),
        !b.isConnectedOnLeft() && !b.isConnectedOnBottom(), !b.isConnectedOnRight() && !b.isConnectedOnBottom());
    juce::Colour top = juce::Colour(0xff2b2f38), bot = juce::Colour(0xff1c1f25);
    if (on) { top = onCol.withMultipliedSaturation(0.8f).withMultipliedBrightness(0.55f); bot = onCol.withMultipliedSaturation(0.9f).withMultipliedBrightness(0.32f); }
    if (over) { top = top.brighter(0.08f); bot = bot.brighter(0.08f); }
    if (down) std::swap(top, bot);
    g.setGradientFill(juce::ColourGradient(top, 0, r.getY(), bot, 0, r.getBottom(), false)); g.fillPath(shape);
    g.setColour(juce::Colours::black.withAlpha(0.55f)); g.strokePath(shape, juce::PathStrokeType(1.0f));
    g.setColour(juce::Colours::white.withAlpha(on ? 0.14f : 0.07f)); g.drawHorizontalLine(int(r.getY() + 1), r.getX() + cr, r.getRight() - cr);
    if (on) {   // glowing indicator under the text
        const float w = std::min(26.0f, r.getWidth() * 0.4f);
        juce::Rectangle<float> led(r.getCentreX() - w / 2, r.getBottom() - 4, w, 2);
        g.setColour(onCol.withAlpha(0.3f)); g.fillRoundedRectangle(led.expanded(2, 1.5f), 2);
        g.setColour(onCol.brighter(0.3f)); g.fillRoundedRectangle(led, 1);
    }
    juce::ignoreUnused(bgc);
}

void PeqLookAndFeel::drawButtonText(juce::Graphics& g, juce::TextButton& b, bool, bool) {
    g.setFont(getTextButtonFont(b, b.getHeight()));
    g.setColour(!b.isEnabled() ? colours::gridText.withAlpha(0.5f) : b.getToggleState() ? juce::Colours::white : colours::curve.withAlpha(0.82f));
    g.drawFittedText(b.getButtonText(), b.getLocalBounds().reduced(4, 1).withTrimmedBottom(b.getToggleState() ? 2 : 0), juce::Justification::centred, 1);
}

void PeqLookAndFeel::drawComboBox(juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box) {
    const auto r = juce::Rectangle<float>(0, 0, float(w), float(h)).reduced(0.5f);
    g.setGradientFill(juce::ColourGradient(juce::Colour(0xff2b2f38), 0, 0, juce::Colour(0xff1c1f25), 0, float(h), false)); g.fillRoundedRectangle(r, 5);
    g.setColour(juce::Colours::black.withAlpha(0.55f)); g.drawRoundedRectangle(r, 5, 1.0f);
    g.setColour(juce::Colours::white.withAlpha(0.07f)); g.drawHorizontalLine(1, 5, float(w) - 5);
    juce::Path arrow; const float ax = float(w) - 14, ay = float(h) * 0.5f;
    arrow.startNewSubPath(ax - 4, ay - 2); arrow.lineTo(ax, ay + 2); arrow.lineTo(ax + 4, ay - 2);
    g.setColour(box.isEnabled() ? colours::gridText.brighter(0.4f) : colours::grid); g.strokePath(arrow, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void PeqLookAndFeel::drawRotarySlider(juce::Graphics& g, int x, int y, int w, int h, float pos, float start, float end, juce::Slider& s) {
    const bool hero = bool(s.getProperties().getWithDefault("hero", false));
    const auto b = juce::Rectangle<float>(float(x), float(y), float(w), float(h)).reduced(hero ? 10.0f : 4.0f);
    const float r = juce::jmin(b.getWidth(), b.getHeight()) * 0.5f;
    const auto c = b.getCentre();
    const auto col = s.findColour(juce::Slider::rotarySliderFillColourId);
    const bool en = s.isEnabled();
    const float arcW = hero ? std::max(4.0f, r * 0.09f) : 3.0f;
    const float a = start + pos * (end - start);
    // tick ring (hero)
    if (hero) {
        g.setColour(colours::gridText.withAlpha(0.45f));
        for (int k = 0; k <= 20; ++k) {
            const float t = start + (end - start) * k / 20.0f, r0 = r + 4, r1 = r + (k % 5 == 0 ? 10.0f : 7.0f);
            g.drawLine(c.x + r0 * std::sin(t), c.y - r0 * std::cos(t), c.x + r1 * std::sin(t), c.y - r1 * std::cos(t), k % 5 == 0 ? 1.4f : 1.0f);
        }
    }
    // track
    juce::Path track; track.addCentredArc(c.x, c.y, r, r, 0, start, end, true);
    g.setColour(juce::Colours::black.withAlpha(0.55f));
    g.strokePath(track, juce::PathStrokeType(arcW + 2, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour(colours::grid.brighter(0.25f));
    g.strokePath(track, juce::PathStrokeType(arcW, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    // value arc with glow (from the centre for bipolar ranges)
    const bool bipolar = s.getMinimum() < 0 && s.getMaximum() > 0;
    const float from = bipolar ? start + (end - start) * float(s.valueToProportionOfLength(0.0)) : start;
    juce::Path val; val.addCentredArc(c.x, c.y, r, r, 0, juce::jmin(from, a), juce::jmax(from, a), true);
    if (en) strokeGlow(g, val, col, arcW);
    else { g.setColour(col.withSaturation(0.1f).withAlpha(0.4f)); g.strokePath(val, juce::PathStrokeType(arcW, juce::PathStrokeType::curved, juce::PathStrokeType::rounded)); }
    // body: machined cap
    const float br = r - arcW - (hero ? 6.0f : 4.0f);
    juce::DropShadow(juce::Colours::black.withAlpha(0.6f), int(hero ? 12 : 6), { 0, hero ? 4 : 2 }).drawForPath(g, [&] { juce::Path e; e.addEllipse(c.x - br, c.y - br, 2 * br, 2 * br); return e; }());
    g.setGradientFill(juce::ColourGradient(juce::Colour(0xff4a505b), c.x - br * 0.6f, c.y - br, juce::Colour(0xff15181d), c.x + br * 0.6f, c.y + br, false));
    g.fillEllipse(c.x - br, c.y - br, 2 * br, 2 * br);
    if (hero) {   // knurled rim + concentric face
        g.setColour(juce::Colours::black.withAlpha(0.35f));
        for (int k = 0; k < 48; ++k) { const float t = k * juce::MathConstants<float>::twoPi / 48; g.drawLine(c.x + (br - 4) * std::sin(t), c.y - (br - 4) * std::cos(t), c.x + br * std::sin(t), c.y - br * std::cos(t), 1.0f); }
        const float fr = br * 0.78f;
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff3a3f49), c.x, c.y - fr, juce::Colour(0xff20242b), c.x, c.y + fr, false));
        g.fillEllipse(c.x - fr, c.y - fr, 2 * fr, 2 * fr);
        g.setColour(juce::Colours::white.withAlpha(0.06f)); g.drawEllipse(c.x - fr, c.y - fr, 2 * fr, 2 * fr, 1.0f);
    }
    g.setColour(juce::Colours::white.withAlpha(0.10f)); g.drawEllipse(c.x - br + 0.5f, c.y - br + 0.5f, 2 * br - 1, 2 * br - 1, 1.0f);
    // pointer: coloured line with a bright tip
    const float p0 = br * (hero ? 0.30f : 0.35f), p1 = br * 0.86f;
    juce::Path ptr; ptr.startNewSubPath(c.x + p0 * std::sin(a), c.y - p0 * std::cos(a)); ptr.lineTo(c.x + p1 * std::sin(a), c.y - p1 * std::cos(a));
    if (en && hero) strokeGlow(g, ptr, col.brighter(0.4f), 2.5f);
    else { g.setColour(en ? colours::curve : colours::gridText); g.strokePath(ptr, juce::PathStrokeType(2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded)); }
    // end labels (hero)
    if (hero) {
        g.setColour(colours::gridText); g.setFont(juce::FontOptions(10.0f));
        const auto minT = s.getProperties().getWithDefault("minText", "").toString(), maxT = s.getProperties().getWithDefault("maxText", "").toString();
        const float ly = c.y + r * 0.78f;
        g.drawText(minT, juce::Rectangle<float>(c.x - r - 10, ly, r * 0.8f, 14), juce::Justification::centredLeft);
        g.drawText(maxT, juce::Rectangle<float>(c.x + r * 0.2f + 10, ly, r * 0.8f, 14), juce::Justification::centredRight);
    }
}
} // namespace peq::ui

namespace peq::ui {
void drawStatusBar(juce::Graphics& g, juce::Rectangle<int> a) {
    const auto sb = a.toFloat();
    g.setGradientFill(juce::ColourGradient(juce::Colour(0xff15181d), 0, sb.getY(), juce::Colour(0xff0f1115), 0, sb.getBottom(), false)); g.fillRect(sb);
    g.setColour(juce::Colours::black.withAlpha(0.6f)); g.drawHorizontalLine(int(sb.getY()), sb.getX(), sb.getRight());
    g.setColour(juce::Colours::white.withAlpha(0.05f)); g.drawHorizontalLine(int(sb.getY()) + 1, sb.getX(), sb.getRight());
}

void styleCaption(juce::Label& l, const juce::String& t, float size) {
    l.setText(t, juce::dontSendNotification); l.setJustificationType(juce::Justification::centred);
    l.setFont(juce::FontOptions(size, juce::Font::bold).withKerningFactor(0.12f)); l.setColour(juce::Label::textColourId, colours::gridText.brighter(0.25f));
    l.setInterceptsMouseClicks(false, false);
}

void makeSegmented(std::initializer_list<juce::TextButton*> bs, juce::Colour on) {
    const int n = int(bs.size()); int i = 0;
    for (auto* b : bs) {
        b->setConnectedEdges((i > 0 ? juce::Button::ConnectedOnLeft : 0) | (i < n - 1 ? juce::Button::ConnectedOnRight : 0));
        b->setColour(juce::TextButton::buttonOnColourId, on); ++i;
    }
}

HeaderControls::HeaderControls(juce::AudioProcessorValueTreeState& s, juce::UndoManager& u, juce::ValueTree uiState, const juce::String& bypassId, juce::Colour sig, bool ab)
    : st(s), um(u), ui(uiState), withAB(ab) {
    undoB.onClick = [this] { um.undo(); }; redoB.onClick = [this] { um.redo(); };
   #if JUCE_MAC
    undoB.setTooltip("Undo (Cmd+Z)"); redoB.setTooltip("Redo (Cmd+Shift+Z)");
   #else
    undoB.setTooltip("Undo (Ctrl+Z)"); redoB.setTooltip("Redo (Ctrl+Shift+Z)");
   #endif
    helpB.setClickingTogglesState(true); helpB.onColour = sig;
    helpB.setToggleState(help::enabled(), juce::dontSendNotification);
    helpB.setTooltip("Help texts: rest the mouse on a control to see what it does. Click to switch them off (applies to all Seb Audio plug-ins).");
    helpB.onClick = [this] { help::setEnabled(helpB.getToggleState()); if (tips) tips->hideTip(); };
    addAndMakeVisible(helpB);
    bypassB.setClickingTogglesState(true); bypassB.onColour = colours::reduction; bypassB.setTooltip("Bypass");
    if (st.getParameter(bypassId) != nullptr) bypassAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(st, bypassId, bypassB);
    for (auto* c : { (juce::Component*) &undoB, (juce::Component*) &redoB, (juce::Component*) &bypassB }) addAndMakeVisible(c);
    if (withAB) {
        aB.setClickingTogglesState(true); bB.setClickingTogglesState(true); aB.setRadioGroupId(4711); bB.setRadioGroupId(4711);
        makeSegmented({ &aB, &bB, &copyB }, sig);
        active = int(ui.getProperty("abSlot", 0));
        (active == 0 ? aB : bB).setToggleState(true, juce::dontSendNotification);
        aB.onClick = [this] { switchAB(0); }; bB.onClick = [this] { switchAB(1); };
        copyB.onClick = [this] { slots[1 - active] = st.copyState(); };
        aB.setTooltip("Settings A"); bB.setTooltip("Settings B"); copyB.setTooltip("Copy the current settings to the other slot");
        for (auto* b : { &aB, &bB, &copyB }) addAndMakeVisible(b);
    }
    timerCallback();
    startTimerHz(8);
}

void HeaderControls::switchAB(int to) {
    if (to == active) return;
    slots[active] = st.copyState();
    if (slots[to].isValid()) st.replaceState(slots[to].createCopy());
    active = to; ui.setProperty("abSlot", to, nullptr);
    if (onStateReplaced) onStateReplaced();
}

void HeaderControls::parentHierarchyChanged() {
    // one hover-help window and the undo keys per editor, owned here so every plug-in gets them without extra code
    if (tips != nullptr) return;
    if (auto* ed = findParentComponentOfClass<juce::AudioProcessorEditor>()) {
        tips = std::make_unique<HelpTooltipWindow>(ed);
        keyHost = ed; ed->addKeyListener(this);
    }
}

HeaderControls::~HeaderControls() { if (keyHost != nullptr) keyHost->removeKeyListener(this); }

bool HeaderControls::keyPressed(const juce::KeyPress& k, juce::Component*) {
    if (!k.getModifiers().isCommandDown() || (k.getKeyCode() != 'Z' && k.getKeyCode() != 'z')) return false;
    if (k.getModifiers().isShiftDown()) um.redo(); else um.undo();
    return true;
}

void HeaderControls::timerCallback() {
    undoB.setEnabled(um.canUndo()); redoB.setEnabled(um.canRedo());
    if (helpB.getToggleState() != help::enabled()) helpB.setToggleState(help::enabled(), juce::dontSendNotification);
    if (bank && presetBox.getSelectedId() != bank->current() + 1) presetBox.setSelectedId(bank->current() + 1, juce::dontSendNotification);
}

void HeaderControls::setPresets(sa::PresetBank& b, juce::AudioProcessor& p) {
    bank = &b; owner = &p;
    auto* root = presetBox.getRootMenu();
    root->addItem(1, "Default");
    std::map<juce::String, juce::PopupMenu> cats; juce::StringArray order;
    for (int i = 1; i < b.count(); ++i) {
        const auto n = b.name(i); const int c = n.indexOf(":");
        const auto cat = c > 0 ? n.substring(0, c).trim() : juce::String("Other");
        const auto item = c > 0 ? n.substring(c + 1).trim() : n;
        if (!order.contains(cat)) order.add(cat);
        cats[cat].addItem(i + 1, item);
    }
    for (auto& c : order) root->addSubMenu(c, cats[c]);
    presetBox.setTextWhenNothingSelected("Presets"); presetBox.setTooltip("Factory presets");
    presetBox.onChange = [this] { const int i = presetBox.getSelectedId() - 1; if (i >= 0 && i != bank->current()) bank->apply(*owner, i, &um); };
    presetBox.setSelectedId(b.current() + 1, juce::dontSendNotification);
    addAndMakeVisible(presetBox);
    resized();
}

void HeaderControls::resized() {
    auto h = getLocalBounds();
    bypassB.setBounds(h.removeFromRight(30)); h.removeFromRight(14);
    if (withAB) { copyB.setBounds(h.removeFromRight(50)); bB.setBounds(h.removeFromRight(30)); aB.setBounds(h.removeFromRight(30)); h.removeFromRight(14); }
    redoB.setBounds(h.removeFromRight(30)); undoB.setBounds(h.removeFromRight(30));
    h.removeFromRight(6); helpB.setBounds(h.removeFromRight(30));
    if (bank) { h.removeFromRight(14); presetBox.setBounds(h.removeFromRight(172)); }
}
} // namespace peq::ui
