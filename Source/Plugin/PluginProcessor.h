#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "../Common/Dsp.h"

class CyberRoomProcessor : public juce::AudioProcessor,
                           private juce::Timer,
                           private juce::AudioProcessorValueTreeState::Listener
{
public:
    CyberRoomProcessor();
    ~CyberRoomProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Cyber Room Pro"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    bool loadProfile (const juce::File&);

    struct Curves { std::vector<double> freq, measured, correction; juce::String name; };
    Curves getCurves() const;

    juce::AudioProcessorValueTreeState apvts;
    std::atomic<float> meters[4] {}; // entrada L/R, salida L/R

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout layout();
    void parameterChanged (const juce::String&, float) override { dirty = true; }
    void timerCallback() override;
    void applyProfileText (const juce::String& text, const juce::String& name);
    void rebuild();
    float value (const char* id) const { return apvts.getRawParameterValue (id)->load(); }

    juce::CriticalSection lock; // protege el perfil y el diseno; el hilo de audio no lo usa
    cyber::Profile profile;
    std::vector<double> measured, correction;
    juce::String profileText, profileName;

    juce::dsp::Convolution convolution { juce::dsp::Convolution::NonUniform { 1024 } };
    juce::dsp::DelayLine<float, juce::dsp::DelayLineInterpolationTypes::None> dryDelay { 1 << 17 };
    juce::AudioBuffer<float> dry;
    juce::SmoothedValue<float> mix, wet, gain;
    std::atomic<bool> dirty { true };
    std::atomic<int> latency { 0 };
    std::atomic<float> headroomDb { 0.0f };
    double sr = 48000.0;
    int blockSize = 512;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CyberRoomProcessor)
};
