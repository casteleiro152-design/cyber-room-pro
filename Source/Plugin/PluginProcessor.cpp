#include "PluginProcessor.h"
#include "PluginEditor.h"

static const char* const designIds[] = { "bass", "mid", "air", "phase", "translation", "safe" };

juce::AudioProcessorValueTreeState::ParameterLayout CyberRoomProcessor::layout()
{
    using F = juce::AudioParameterFloat;
    using B = juce::AudioParameterBool;
    using C = juce::AudioParameterChoice;
    auto id = [] (const char* s) { return juce::ParameterID (s, 1); };
    using R = juce::NormalisableRange<float>;

    juce::AudioProcessorValueTreeState::ParameterLayout l;
    l.add (std::make_unique<F> (id ("bass"), "Bass Tilt", R (-6.0f, 6.0f, 0.1f), 0.0f),
           std::make_unique<F> (id ("mid"), "Mid Dip", R (-4.0f, 0.0f, 0.1f), 0.0f),
           std::make_unique<F> (id ("air"), "Air", R (0.0f, 6.0f, 0.1f), 0.0f),
           std::make_unique<F> (id ("mix"), "Dry/Wet", R (0.0f, 100.0f, 1.0f), 100.0f),
           std::make_unique<C> (id ("phase"), "Phase Mode", juce::StringArray { "Zero Latency", "Mixed Phase", "Linear Phase" }, 0),
           std::make_unique<C> (id ("translation"), "Translation Check", juce::StringArray { "Flat", "Car", "Laptop", "Phone" }, 0),
           std::make_unique<B> (id ("safe"), "Safe Headroom", true),
           std::make_unique<B> (id ("mono"), "Mono", false),
           std::make_unique<B> (id ("swap"), "L/R Swap", false),
           std::make_unique<B> (id ("bypass"), "Bypass", false));
    return l;
}

CyberRoomProcessor::CyberRoomProcessor()
    : AudioProcessor (BusesProperties()
          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMETERS", layout())
{
    for (auto* id : designIds) apvts.addParameterListener (id, this);
    startTimerHz (10);
}

CyberRoomProcessor::~CyberRoomProcessor()
{
    stopTimer();
    for (auto* id : designIds) apvts.removeParameterListener (id, this);
}

bool CyberRoomProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    return l.getMainInputChannelSet() == juce::AudioChannelSet::stereo()
        && l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

void CyberRoomProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    const juce::ScopedLock sl (lock);
    sr = sampleRate;
    blockSize = juce::jmax (1, samplesPerBlock);
    const juce::dsp::ProcessSpec spec { sr, (juce::uint32) blockSize, 2 };

    rebuild(); // cargar el filtro antes de preparar la convolucion
    convolution.prepare (spec);
    dryDelay.prepare (spec);
    dryDelay.reset();
    dry.setSize (2, blockSize);

    for (auto* s : { &mix, &wet, &gain }) s->reset (sr, 0.03);
    mix.setCurrentAndTargetValue (value ("mix") * 0.01f);
    wet.setCurrentAndTargetValue (value ("bypass") > 0.5f ? 0.0f : 1.0f);
    gain.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (headroomDb.load()));
}

void CyberRoomProcessor::timerCallback()
{
    if (dirty.load()) rebuild();
}

void CyberRoomProcessor::rebuild()
{
    int newLatency = 0;
    {
        const juce::ScopedLock sl (lock);
        dirty = false;

        std::vector<double> corr[2];
        if (profile.valid())
        {
            corr[0] = cyber::correctionFor (profile.freq, profile.left);
            corr[1] = cyber::correctionFor (profile.freq, profile.right);
        }

        measured.clear();
        correction.clear();
        if (profile.valid())
        {
            for (size_t i = 0; i < profile.freq.size(); ++i)
            {
                measured.push_back (0.5 * (profile.left[i] + profile.right[i]));
                correction.push_back (0.5 * (corr[0][i] + corr[1][i]));
            }
        }

        cyber::Voicing v;
        v.bass = value ("bass");
        v.mid = value ("mid");
        v.air = value ("air");
        v.translation = (int) value ("translation");
        const int phase = (int) value ("phase");

        juce::AudioBuffer<float> ir (2, cyber::firLength (sr));
        double peak = 0.0;
        for (int ch = 0; ch < 2; ++ch)
        {
            const auto h = cyber::designFir (profile.freq, corr[ch], v, phase, sr);
            peak = juce::jmax (peak, cyber::peakGainDb (h));
            ir.copyFrom (ch, 0, h.data(), (int) h.size());
        }

        headroomDb = value ("safe") > 0.5f ? (float) -peak : 0.0f;
        newLatency = cyber::latencyFor (phase, sr);
        latency = newLatency;

        convolution.loadImpulseResponse (std::move (ir), sr,
                                         juce::dsp::Convolution::Stereo::yes,
                                         juce::dsp::Convolution::Trim::no,
                                         juce::dsp::Convolution::Normalise::no);
    }

    setLatencySamples (newLatency);
}

void CyberRoomProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    if (buffer.getNumChannels() < 2) return;

    mix.setTargetValue (value ("mix") * 0.01f);
    wet.setTargetValue (value ("bypass") > 0.5f ? 0.0f : 1.0f);
    gain.setTargetValue (juce::Decibels::decibelsToGain (headroomDb.load()));
    const bool mono = value ("mono") > 0.5f, swap = value ("swap") > 0.5f;
    dryDelay.setDelay ((float) latency.load());

    float peaks[4] {};
    for (int start = 0; start < buffer.getNumSamples(); start += blockSize)
    {
        const int n = juce::jmin (blockSize, buffer.getNumSamples() - start);
        auto* l = buffer.getWritePointer (0, start);
        auto* r = buffer.getWritePointer (1, start);

        for (int i = 0; i < n; ++i)
        {
            peaks[0] = juce::jmax (peaks[0], std::abs (l[i]));
            peaks[1] = juce::jmax (peaks[1], std::abs (r[i]));
            if (swap) std::swap (l[i], r[i]);
            if (mono) l[i] = r[i] = 0.5f * (l[i] + r[i]);
            dryDelay.pushSample (0, l[i]);
            dryDelay.pushSample (1, r[i]);
            dry.setSample (0, i, dryDelay.popSample (0));
            dry.setSample (1, i, dryDelay.popSample (1));
        }

        float* channels[] = { l, r };
        juce::dsp::AudioBlock<float> block (channels, 2, (size_t) n);
        convolution.process (juce::dsp::ProcessContextReplacing<float> (block));

        for (int i = 0; i < n; ++i)
        {
            const float m = mix.getNextValue() * wet.getNextValue();
            const float g = gain.getNextValue(); // igual en seco: comparacion a mismo volumen
            l[i] = (dry.getSample (0, i) * (1.0f - m) + l[i] * m) * g;
            r[i] = (dry.getSample (1, i) * (1.0f - m) + r[i] * m) * g;
            peaks[2] = juce::jmax (peaks[2], std::abs (l[i]));
            peaks[3] = juce::jmax (peaks[3], std::abs (r[i]));
        }
    }
    for (int i = 0; i < 4; ++i)
        meters[i] = juce::jmax (peaks[i], meters[i].load() * 0.9f);
}

void CyberRoomProcessor::applyProfileText (const juce::String& text, const juce::String& name)
{
    const juce::ScopedLock sl (lock);
    profile = cyber::parseProfile (text.toStdString());
    profileText = profile.valid() ? text : juce::String();
    profileName = profile.valid() ? name : juce::String();
    dirty = true;
}

bool CyberRoomProcessor::loadProfile (const juce::File& file)
{
    const auto text = file.loadFileAsString();
    auto parsed = cyber::parseProfile (text.toStdString());
    if (! parsed.valid()) return false;

    {
        const juce::ScopedLock sl (lock);
        profile = std::move (parsed);
        profileText = text;
        profileName = file.getFileNameWithoutExtension();
        dirty = true;
    }

    rebuild();

    juce::MessageManager::callAsync ([this]
    {
        updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));
    });
    return true;
}

CyberRoomProcessor::Curves CyberRoomProcessor::getCurves() const
{
    const juce::ScopedLock sl (lock);
    if (profile.freq.size() != measured.size() || profile.freq.size() != correction.size())
        return { {}, {}, {}, profileName };
    return { profile.freq, measured, correction, profileName };
}

void CyberRoomProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    auto state = apvts.copyState();
    {
        const juce::ScopedLock sl (lock);
        state.setProperty ("profileText", profileText, nullptr);
        state.setProperty ("profileName", profileName, nullptr);
    }
    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, dest);
}

void CyberRoomProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size))
        if (xml->hasTagName (apvts.state.getType()))
        {
            const auto state = juce::ValueTree::fromXml (*xml);
            apvts.replaceState (state);
            applyProfileText (state.getProperty ("profileText").toString(),
                              state.getProperty ("profileName").toString());
        }
}

juce::AudioProcessorEditor* CyberRoomProcessor::createEditor() { return new CyberRoomEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new CyberRoomProcessor(); }
