#include "PluginEditor.h"

using namespace rev;

namespace {
const juce::Colour kBg(0xff14161a), kPanel(0xff1f2329), kAccent(0xffe8a33d), kText(0xffd8dbe0), kDim(0xff8a909a);
}

void LeadlineEditor::Cell::resized() {
  auto r = getLocalBounds().reduced(2);
  label.setBounds(r.removeFromTop(16));
  if (slider) slider->setBounds(r);
  if (combo) combo->setBounds(r.withSizeKeepingCentre(r.getWidth(), 24).translated(0, -8));
}

void LeadlineEditor::Panel::paint(juce::Graphics& g) {
  auto b = getLocalBounds().toFloat().reduced(2.f);
  g.setColour(kPanel);
  g.fillRoundedRectangle(b, 8.f);
  g.setColour(kAccent);
  g.setFont(juce::Font(13.f, juce::Font::bold));
  g.drawText(title.toUpperCase(), getLocalBounds().withHeight(header).reduced(pad + 2, 0), juce::Justification::centredLeft);
}

void LeadlineEditor::Panel::resized() {
  auto area = getLocalBounds().withTrimmedTop(header).reduced(pad, 0);
  for (int i = 0; i < cells.size(); ++i)
    cells[i]->setBounds(area.getX() + (i % cols) * cellW, area.getY() + (i / cols) * cellH, cellW, cellH);
}

void LeadlineEditor::Content::layoutFor(int width) {
  const int margin = 6;
  int x = margin, y = margin, rowH = 0;
  for (auto* p : panels) {
    const int w = p->naturalWidth(), h = p->naturalHeight();
    if (x + w > width - margin && x > margin) { x = margin; y += rowH + margin; rowH = 0; }
    p->setBounds(x, y, w, h);
    x += w + margin; rowH = std::max(rowH, h);
  }
  setSize(width, y + rowH + margin);
}

LeadlineEditor::LeadlineEditor(LeadlineProcessor& p)
    : AudioProcessorEditor(&p), proc(p),
      keyboard(p.keyboardState, juce::MidiKeyboardComponent::horizontalKeyboard) {
  laf.setColour(juce::Slider::rotarySliderFillColourId, kAccent);
  laf.setColour(juce::Slider::thumbColourId, kText);
  laf.setColour(juce::Slider::rotarySliderOutlineColourId, juce::Colour(0xff3a404a));
  laf.setColour(juce::Slider::textBoxTextColourId, kText);
  laf.setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
  laf.setColour(juce::Label::textColourId, kDim);
  laf.setColour(juce::ComboBox::backgroundColourId, juce::Colour(0xff2b3038));
  laf.setColour(juce::ComboBox::textColourId, kText);
  laf.setColour(juce::ComboBox::outlineColourId, juce::Colour(0xff3a404a));
  laf.setColour(juce::ComboBox::arrowColourId, kAccent);
  laf.setColour(juce::PopupMenu::backgroundColourId, juce::Colour(0xff23272e));
  laf.setColour(juce::PopupMenu::textColourId, kText);
  laf.setColour(juce::PopupMenu::highlightedBackgroundColourId, kAccent.darker(0.4f));
  setLookAndFeel(&laf);

  const ParamDef* t = paramTable();
  Panel* current = nullptr;
  juce::String currentGroup;
  for (int i = 0; i < numParams; ++i) {
    const ParamDef& d = t[i];
    if (current == nullptr || currentGroup != d.group) {
      current = content.panels.add(new Panel());
      current->title = d.group; currentGroup = d.group;
      content.addAndMakeVisible(current);
    }
    auto* cell = current->cells.add(new Cell());
    current->addAndMakeVisible(cell);
    cell->label.setText(d.name, juce::dontSendNotification);
    cell->label.setJustificationType(juce::Justification::centred);
    cell->label.setFont(juce::Font(12.f));
    cell->addAndMakeVisible(cell->label);

    if (d.kind == 1) {
      cell->combo = std::make_unique<juce::ComboBox>();
      cell->combo->addItemList(juce::StringArray::fromTokens(d.choices, "|", ""), 1);
      cell->addAndMakeVisible(*cell->combo);
      cell->comboAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(proc.apvts, d.id, *cell->combo);
    } else {
      cell->slider = std::make_unique<juce::Slider>(juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow);
      cell->slider->setTextBoxStyle(juce::Slider::TextBoxBelow, false, 70, 16);
      cell->slider->setDoubleClickReturnValue(true, d.def);
      cell->slider->setNumDecimalPlacesToDisplay(d.kind == 2 ? 0 : (d.mx - d.mn > 100 ? 0 : 2));
      cell->addAndMakeVisible(*cell->slider);
      cell->sliderAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(proc.apvts, d.id, *cell->slider);
    }
  }
  // Column counts per panel.
  for (auto* p : content.panels) {
    const int n = p->cells.size();
    p->cols = n <= 4 ? n : (n <= 6 ? 3 : (n <= 9 ? 3 : 3));
    if (p->title == "Oscillator 1" || p->title == "Oscillator 2") p->cols = 3;
    if (p->title == "Filter") p->cols = 4;
    if (p->title == "Mod Matrix") p->cols = 3;
    p->setSize(p->naturalWidth(), p->naturalHeight());
  }

  viewport.setViewedComponent(&content, false);
  viewport.setScrollBarsShown(true, false);
  addAndMakeVisible(viewport);
  keyboard.setKeyWidth(26.f);
  keyboard.setLowestVisibleKey(36);
  keyboard.setColour(juce::MidiKeyboardComponent::keyDownOverlayColourId, kAccent);
  keyboard.setColour(juce::MidiKeyboardComponent::mouseOverKeyOverlayColourId, kAccent.withAlpha(0.4f));
  addAndMakeVisible(keyboard);

  setResizable(true, true);
  setResizeLimits(520, 420, 1800, 1200);
  setSize(1020, 640);
}

LeadlineEditor::~LeadlineEditor() { setLookAndFeel(nullptr); }

void LeadlineEditor::paint(juce::Graphics& g) {
  g.fillAll(kBg);
  g.setColour(kAccent);
  g.setFont(juce::Font(22.f, juce::Font::bold));
  g.drawText("LEADLINE", 14, 6, 240, 30, juce::Justification::centredLeft);
  g.setColour(kDim);
  g.setFont(juce::Font(12.f));
  g.drawText("Nord Lead-style arpeggiator synth", 170, 6, 400, 30, juce::Justification::centredLeft);
}

void LeadlineEditor::resized() {
  auto r = getLocalBounds();
  r.removeFromTop(40);
  keyboard.setBounds(r.removeFromBottom(70));
  viewport.setBounds(r);
  content.layoutFor(viewport.getMaximumVisibleWidth());
}
