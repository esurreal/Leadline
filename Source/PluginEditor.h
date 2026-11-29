#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include "PluginProcessor.h"

// Auto-generated editor: one panel per parameter group, built from the parameter table.
class LeadlineEditor : public juce::AudioProcessorEditor {
public:
  explicit LeadlineEditor(LeadlineProcessor&);
  ~LeadlineEditor() override;
  void paint(juce::Graphics&) override;
  void resized() override;

private:
  struct Cell : juce::Component {
    juce::Label label;
    std::unique_ptr<juce::Slider> slider;
    std::unique_ptr<juce::ComboBox> combo;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> sliderAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> comboAtt;
    void resized() override;
  };

  struct Panel : juce::Component {
    juce::String title;
    int cols = 1;
    juce::OwnedArray<Cell> cells;
    static constexpr int cellW = 84, cellH = 92, header = 24, pad = 8;
    int naturalWidth() const { return cols * cellW + pad * 2; }
    int naturalHeight() const { return header + ((cells.size() + cols - 1) / cols) * cellH + pad; }
    void paint(juce::Graphics&) override;
    void resized() override;
  };

  struct Content : juce::Component {
    juce::OwnedArray<Panel> panels;
    void layoutFor(int width);
    void resized() override {}
  };

  LeadlineProcessor& proc;
  juce::LookAndFeel_V4 laf;
  Content content;
  juce::Viewport viewport;
  juce::MidiKeyboardComponent keyboard;

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(LeadlineEditor)
};
