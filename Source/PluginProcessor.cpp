#include "PluginProcessor.h"
#include "PluginEditor.h"

using namespace rev;

juce::AudioProcessorValueTreeState::ParameterLayout LeadlineProcessor::createLayout() {
  juce::AudioProcessorValueTreeState::ParameterLayout layout;
  const ParamDef* t = paramTable();
  for (int i = 0; i < numParams; ++i) {
    const ParamDef& d = t[i];
    const juce::ParameterID pid{d.id, 1};
    // Names must be unique per plugin for hosts, so prefix with the group.
    const juce::String fullName = juce::String(d.group) + " " + d.name;
    if (d.kind == 1) {
      layout.add(std::make_unique<juce::AudioParameterChoice>(
          pid, fullName, juce::StringArray::fromTokens(d.choices, "|", ""), (int)d.def));
    } else if (d.kind == 2) {
      layout.add(std::make_unique<juce::AudioParameterInt>(pid, fullName, (int)d.mn, (int)d.mx, (int)d.def));
    } else {
      layout.add(std::make_unique<juce::AudioParameterFloat>(
          pid, fullName, juce::NormalisableRange<float>(d.mn, d.mx, 0.0f, d.skew), d.def));
    }
  }
  return layout;
}

LeadlineProcessor::LeadlineProcessor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "STATE", createLayout()) {
  for (int i = 0; i < numParams; ++i) raw[(size_t)i] = apvts.getRawParameterValue(paramTable()[i].id);
}

void LeadlineProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
  synth.prepare(sampleRate);
  scratch.assign((size_t)std::max(1, samplesPerBlock), 0.f);
}

bool LeadlineProcessor::isBusesLayoutSupported(const BusesLayout& l) const {
  return l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

void LeadlineProcessor::handleMidi(const juce::MidiMessage& m) {
  if (m.isNoteOn()) synth.noteOn(m.getNoteNumber(), m.getFloatVelocity());
  else if (m.isNoteOff()) synth.noteOff(m.getNoteNumber());
  else if (m.isPitchWheel()) synth.setPitchBend((float)(m.getPitchWheelValue() - 8192) / 8192.f);
  else if (m.isAllNotesOff() || m.isAllSoundOff()) synth.allNotesOff();
  else if (m.isController()) {
    if (m.getControllerNumber() == 1) synth.setModWheel((float)m.getControllerValue() / 127.f);
    else if (m.getControllerNumber() == 64) synth.setSustain(m.getControllerValue() >= 64);
  }
}

void LeadlineProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
  juce::ScopedNoDenormals noDenormals;
  const int n = buffer.getNumSamples();
  buffer.clear();

  // On-screen / computer keyboard events join the host MIDI stream.
  keyboardState.processNextMidiBuffer(midi, 0, n, true);

  for (int i = 0; i < numParams; ++i) values[(size_t)i] = raw[(size_t)i]->load();
  synth.setParams(values.data());

  double bpm = 120.0;
  if (auto* ph = getPlayHead())
    if (auto pos = ph->getPosition())
      if (auto b = pos->getBpm()) bpm = *b;
  synth.setBpm(bpm);

  // Lock the arpeggiator, LFO and delay to the host's beat position while it plays.
  bool playing = false; double ppq = 0.0;
  if (auto* ph = getPlayHead())
    if (auto pos = ph->getPosition()) {
      if (auto q = pos->getPpqPosition()) { ppq = *q; playing = pos->getIsPlaying(); }
    }
  synth.setTransport(playing, ppq);

  float* L = buffer.getWritePointer(0);
  float* R = buffer.getNumChannels() > 1 ? buffer.getWritePointer(1) : nullptr;
  if (R == nullptr) {
    if ((int)scratch.size() < n) scratch.resize((size_t)n);
    R = scratch.data();
  }

  int pos = 0;
  for (const auto meta : midi) {
    const int t = juce::jlimit(0, n, meta.samplePosition);
    if (t > pos) { synth.render(L + pos, R + pos, t - pos); pos = t; }
    handleMidi(meta.getMessage());
  }
  if (pos < n) synth.render(L + pos, R + pos, n - pos);
}

juce::AudioProcessorEditor* LeadlineProcessor::createEditor() { return new LeadlineEditor(*this); }

void LeadlineProcessor::getStateInformation(juce::MemoryBlock& dest) {
  if (auto xml = apvts.copyState().createXml()) copyXmlToBinary(*xml, dest);
}

void LeadlineProcessor::setStateInformation(const void* data, int size) {
  if (auto xml = getXmlFromBinary(data, size))
    if (xml->hasTagName(apvts.state.getType())) apvts.replaceState(juce::ValueTree::fromXml(*xml));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new LeadlineProcessor(); }
