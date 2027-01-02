#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include <array>
#include <atomic>
#include "dsp/FdnReverb.h"
#include "dsp/GateDucker.h"

namespace sdverb
{

struct ScopePoint
{
    float dryPeak = 0.0f;
    float wetPeak = 0.0f;
    float duckGain = 1.0f;
};

/**
 * Lock-free SPSC FIFO for transferring 8 ms downsampled envelope points to the GUI thread.
 */
class ScopeFifo
{
public:
    static constexpr int kCapacity = 256;

    void reset() noexcept
    {
        fifo.reset();
        buffer.fill({});
    }

    void push(const ScopePoint& point) noexcept
    {
        const auto scope = fifo.write(1);
        if (scope.blockSize1 > 0)
            buffer[static_cast<size_t>(scope.startIndex1)] = point;
    }

    template <typename Callback>
    void drain(Callback&& onPoint) noexcept
    {
        const int numReady = fifo.getNumReady();
        if (numReady <= 0)
            return;

        const auto scope = fifo.read(numReady);
        for (int i = 0; i < scope.blockSize1; ++i)
            onPoint(buffer[static_cast<size_t>(scope.startIndex1 + i)]);
        for (int i = 0; i < scope.blockSize2; ++i)
            onPoint(buffer[static_cast<size_t>(scope.startIndex2 + i)]);
    }

private:
    juce::AbstractFifo fifo { kCapacity };
    std::array<ScopePoint, kCapacity> buffer {};
};

} // namespace sdverb

class SDVerbAudioProcessor : public juce::AudioProcessor, private juce::Timer
{
public:
    SDVerbAudioProcessor();
    ~SDVerbAudioProcessor() override = default;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;

    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    // Host bypass: dry pass-through at 0 latency (the plugin
    // reports 0 latency in normal processing too). JUCE's default
    // bypass clears output channels that have no matching input
    // channel, which silences the right channel for mono input;
    // this override duplicates mono input to both outputs. On
    // bypass entry the tail fades out over kBypassFadeMs (the wet
    // tail, scaled by Mix, keeps playing into the dry signal)
    // and only then is the DSP state reset (see the .cpp), so
    // unbypassing never resumes a stale tail but the reverb does
    // not cut dead the moment bypass is engaged.
    void processBlockBypassed(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override;

    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram(int index) override;
    const juce::String getProgramName(int index) override;
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState& getAPVTS() noexcept { return apvts; }
    sdverb::ScopeFifo& getScopeFifo() noexcept { return scopeFifo; }

    int getGateStateAtomic() const noexcept { return gateStateAtomic.load(std::memory_order_relaxed); }
    float getDuckGainAtomic() const noexcept { return duckGainAtomic.load(std::memory_order_relaxed); }
    bool isLimiterActive() const noexcept { return outLimActiveAtomic.load(std::memory_order_relaxed); }
    bool isAudioSilent() const noexcept { return audioSilentAtomic.load(std::memory_order_relaxed); }
    double getLastKnownBpm() const noexcept { return lastBpmAtomic.load(std::memory_order_relaxed); }
    // v1.6.2 (F2): whether the SHIMMER read is currently skipped
    // because the stability cap squeezed the effective gain below
    // audibility, and the last effective shimmer gain itself.
    // Mirrored from the FDN core at the end of each processBlock.
    bool isShimmerSkipped() const noexcept { return shimSkippedAtomic.load(std::memory_order_relaxed); }
    float getEffectiveShimGain() const noexcept { return effectiveShimGainAtomic.load(std::memory_order_relaxed); }

    // --- v1.4.0: A/B slots and Mix lock (editor-driven, not part of the
    // saved state). Slots hold full APVTS snapshots (copyState /
    // replaceState, the same mechanism SD-Blast uses). recallAbSlot
    // notifies the host for changed parameters, exactly like a preset
    // change; it is a deliberate user gesture, not a state restore
    // (the L4 silent-restore rule applies to setStateInformation only).
    void storeAbSlot(int slot);
    void recallAbSlot(int slot);
    int getAbActiveSlot() const noexcept { return abActiveSlot.load(std::memory_order_relaxed); }
    bool hasAbSlot(int slot) const noexcept;
    void setMixLock(bool locked) noexcept { mixLockAtomic.store(locked, std::memory_order_relaxed); }
    bool getMixLock() const noexcept { return mixLockAtomic.load(std::memory_order_relaxed); }
    // Applies a factory program, keeping the current Mix value when
    // Mix lock is on (the Mix is restored with host notification, as a
    // deliberate user edit). Host-driven program changes should keep
    // calling setCurrentProgram() directly (no Mix lock).
    void applyProgramWithMixLock(int index);

    // --- Convolution (CONV mode) ---
    // Loads a user IR file (WAV/AIFF/FLAC, truncated to kMaxUserIrSeconds).
    // On success the IR source is stored, ir_select is set to "User File",
    // and the convolution IR is rebuilt (via the timer). Returns false if the
    // file could not be read; the previous IR is kept in that case.
    // notifyHost=false during state restore (v1.3.2 L4 fix): changing
    // ir_select must not notify the host while a project is loading, or
    // REAPER may record the change as automation.
    bool loadUserIrFile(const juce::File& file, bool notifyHost = true);
    // irLock-guarded (see the IR members below): these may be called
    // from the message thread while setStateInformation() runs on
    // another thread.
    bool hasUserIr() const;
    juce::String getUserIrPath() const;
    // Audit fix (P0): true when a saved project named a user IR file
    // that no longer exists at load time, so the plugin fell back to
    // the built-in Hall IR. The editor shows the missing path; the
    // flag clears when a user IR loads successfully or a state with
    // no user IR path is restored.
    bool isUserIrMissing() const noexcept { return userIrMissingAtomic.load(std::memory_order_relaxed); }
    juce::String getMissingUserIrPath() const;
    // v1.6.2 (F5): true while trig_source is External but no
    // sidechain bus is connected, so the detector has fallen back
    // to the dry input. Same pattern as the missing-IR flag: one
    // atomic, mirrored from processBlock for the editor.
    bool isExtTrigFallback() const noexcept { return extTrigFallbackAtomic.load(std::memory_order_relaxed); }
    // v1.6.2 (F5): CONV has no Freeze: while the mode is CONV,
    // turn the freeze parameter back to 0 as a host parameter
    // (with notification, so the button and the automation lane
    // agree). Called from the timer, never from the audio thread.
    void applyConvFreezeRule();
    // Display name for the current IR ("Room 0.8s", "Hall 2.0s", or the file name)
    juce::String getCurrentIrDisplayName() const;
    // Rebuilds the convolution IR from the current parameters right now
    // (off the audio thread). The timer calls this periodically as well.
    void refreshConvolutionIr();
    int getConvolutionLatency() const noexcept { return convolution.getLatency(); }
    int getCurrentIrSizeSamples() const noexcept { return convolution.getCurrentIRSize(); }

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    // Built-in generated IR lengths (seconds): Room 0.8, Plate 1.2, Hall 2.0
    static constexpr double kBuiltInIrLengths[3] = { 0.8, 1.2, 2.0 };
    // v1.3.1: user IRs are truncated to 2.0 s (was 5.0 s). The longest
    // built-in IR is 2.0 s, and longer user IRs cost proportionally more
    // convolution CPU for tail energy that is already below the audible
    // range after the Decay fade.
    static constexpr double kMaxUserIrSeconds = 2.0;
    // State schema version (audit fix P1, same pattern as SD-Voice):
    // 2 = the saved state carries the A/B slots (ABSlotA / ABSlotB
    // child elements) and the active slot (abActiveSlot attribute).
    // States without the attribute are version 1: they load with
    // empty A/B slots, as before.
    static constexpr int kStateSchemaVersion = 2;
    // v1.3.1: Freeze tail exhaustion (see the .cpp): true once the frozen
    // tail has fallen below -90 dBFS for 0.5 s, so the core can be skipped.
    bool isFreezeTailExhausted() const noexcept { return freezeExhausted; }

private:
    static float getRateBeats(int rateIndex) noexcept;
    static float getPreDelayRateBeats(int rateIndex) noexcept;
    static sdverb::FdnReverb::Algorithm algoFromIndex(int idx) noexcept;
    // Pitch ratios for shim_interval: +12, +7, +19 semitones
    static constexpr float kShimRatios[3] = { 2.0f, 1.498307f, 2.996614f };
    static constexpr float kSilenceThreshold = 3.16227766e-5f; // -90 dB

    // Shared per-sample post-core: gate/ducker -> width -> mix -> scope
    // -> silence. Used by both the FDN/Schroeder loop and the
    // convolution path. Output gain / limiter are NOT done here: they
    // run in applyOutputStage() as a separate pass over the finished
    // block, so this inlined hot loop keeps its v1.3.2 shape and speed.
    // detL/detR is the gate/ducker detection signal: normally the dry
    // input, or the external sidechain bus (channels 3/4) when
    // trig_source is External and the host connected that bus.
    inline sdverb::GateDucker::ProcessResult processPostCore(
        float dryL, float dryR, float wetL, float wetR,
        bool gateEnabled, float gateThresh, int holdSamples, float gateRelMs, float duckAmt,
        float width, float mix, bool isPlaying, float& outL, float& outR,
        float detL, float detR,
        int duckMode = 0, float lrDelayMs = 0.0f,
        float duckThreshDb = -36.0f, float duckRatio = 1.0f,
        float duckReleaseMs = 80.0f, int mixLaw = 0);

    // v1.4.0 output stage (separate pass over the finished block or
    // chunk): output gain (linear, from the smoother) + soft limiter
    // (ceiling -0.2 dBFS, stereo-linked). Runs after processPostCore,
    // so the sample order and the limiter state evolution are exactly
    // as if it ran per sample inside the loop.
    void applyOutputStage(float* outL, float* outR, int numSamples, bool outLimitOn);

    // Resets every piece of DSP state (reverb core, convolution,
    // gate/ducker, wet path, limiter, tail modes, freeze). Called
    // once the bypass fade-out has finished (and never during normal
    // processing); plain member writes and buffer fills only, so it
    // is audio-thread safe. Also clears the scope FIFO, so the GUI
    // envelope display blanks on bypass instead of holding the last
    // pre-bypass points (audit fix P2).
    void applyProgramInternal(int index, bool preserveMix);
    void sanitizeSlotStateTree(juce::ValueTree& tree, bool stripAbHolders = false) const;
    void resetDspState();

    // Host-bypass tail fade-out (audit fix P1): runs the reverb core
    // with zero input over the bypassed block and adds the fading wet
    // tail (scaled by Mix) to the dry pass-through. Called from
    // processBlockBypassed() while bypassFadeRemaining > 0; processes
    // at most bypassFadeRemaining samples of this block and returns
    // how many samples were faded (the rest of the block stays dry).
    // The FDN/Schroeder cores run through reverbEngine directly and
    // CONV runs the convolver on zero input, both with the current
    // parameter values; gate/ducker, width and the output stage are
    // not applied to the fading tail (the tail is the raw wet signal
    // at the Mix level heard before bypass). Tail modes are not
    // applied either (their envelope follows live dry input).
    int processBypassFade(juce::AudioBuffer<float>& buffer, int numSamples);

    // v1.6.2 (F4): the wet gain for this sample while a topology
    // change is fading (equal-power out / in), 1.0 otherwise.
    // Advances the fade by one sample; call once per output sample.
    float nextAlgoFadeGain() noexcept;
    // v1.6.2 (F4): re-evaluates the running algorithm against the
    // parameter at the start of a block: a same-family FDN switch
    // moves at once (the engine keeps the tail), a topology change
    // starts the fade-out, and a retarget / cancel during the
    // fade-out is handled here. Called from processBlock only.
    void updateAlgoTransition(int targetAlgoIdx) noexcept;
    // v1.6.2 (F4): completes a finished fade phase at a block
    // boundary: after the fade-out, swaps and resets the core and
    // starts the fade-in; after the fade-in, clears the state.
    void finalizeAlgoTransition() noexcept;
    // v1.6.2 (F4): switches the running core to a new topology and
    // resets it (delay lines, convolver, freeze exhaustion). Only
    // called behind the fade-out, never mid-block.
    void switchAlgorithmCore(int newAlgoIdx) noexcept;
    // v1.6.2 (F11): one parameter value through the preset path
    // (beginChangeGesture / setValueNotifyingHost /
    // endChangeGesture), shared by applyProgramInternal and
    // recallAbSlot so A/B recall notifies exactly like a preset.
    void setParamValueNotifying(const juce::String& id, float plainValue);

    // Timer: rebuilds the convolution IR when a relevant parameter changed
    // (ir_select / ir_reverse / size / decay / sample rate / user IR source).
    void timerCallback() override;
    void rebuildConvolutionIr(bool force);
    static juce::AudioBuffer<float> generateBuiltInIr(int index, double sampleRate);
    // v1.3.1: built-in IRs are generated once per sample rate and cached,
    // so changing Size / Decay (which rebuilds the effective IR) no longer
    // regenerates up to 2 s of noise with an RNG and a pow() per sample.
    // Only the selected IR is ever generated; unused IRs are not loaded.
    // Must be called with irLock held: it returns a reference into the
    // cache, which another thread could otherwise clear mid-copy.
    const juce::AudioBuffer<float>& getBuiltInIr(int index, double sampleRate);

    juce::AudioProcessorValueTreeState apvts;

    // Raw parameter pointers (atomic)
    std::atomic<float>* algoParam        = nullptr;
    std::atomic<float>* sizeParam        = nullptr;
    std::atomic<float>* decayParam       = nullptr;
    std::atomic<float>* pdlySyncParam    = nullptr;
    std::atomic<float>* predelayParam    = nullptr;
    std::atomic<float>* pdlyRateParam    = nullptr;
    std::atomic<float>* dampingParam     = nullptr;
    std::atomic<float>* inHpfParam       = nullptr;
    std::atomic<float>* inLpfParam       = nullptr;
    std::atomic<float>* gateEnabledParam = nullptr;
    std::atomic<float>* gateThreshParam  = nullptr;
    std::atomic<float>* gateSyncParam    = nullptr;
    std::atomic<float>* gateHoldParam    = nullptr;
    std::atomic<float>* gateRateParam    = nullptr;
    std::atomic<float>* gateRelParam     = nullptr;
    std::atomic<float>* duckAmountParam  = nullptr;
    // v1.4.0 parameters (appended; existing parameter order is unchanged)
    std::atomic<float>* duckThreshParam  = nullptr;
    std::atomic<float>* duckRatioParam   = nullptr;
    std::atomic<float>* duckReleaseParam = nullptr;
    std::atomic<float>* outGainParam     = nullptr;
    std::atomic<float>* outLimitParam    = nullptr;
    std::atomic<float>* erBalanceParam   = nullptr;
    std::atomic<float>* erSizeParam      = nullptr;
    // v1.5.0 parameters (appended; existing parameter order is unchanged).
    // decayLow is the low band of the band-Decay set (see FactoryPresets).
    std::atomic<float>* decayLowParam    = nullptr;
    std::atomic<float>* decayMidParam    = nullptr;
    std::atomic<float>* decayHighParam   = nullptr;
    std::atomic<float>* modRateParam     = nullptr;
    std::atomic<float>* diffusionParam   = nullptr;
    std::atomic<float>* tailModeParam    = nullptr;
    std::atomic<float>* lofiEnabledParam = nullptr;
    std::atomic<float>* widthParam       = nullptr;
    std::atomic<float>* mixParam         = nullptr;
    // v1.2.0 parameters (appended; existing parameter order is unchanged)
    std::atomic<float>* modDepthParam    = nullptr;
    std::atomic<float>* shimAmountParam  = nullptr;
    std::atomic<float>* shimIntervalParam = nullptr;
    std::atomic<float>* irSelectParam    = nullptr;
    std::atomic<float>* irReverseParam   = nullptr;
    // v1.3.0 parameters (appended; existing parameter order is unchanged)
    std::atomic<float>* bpmManualParam   = nullptr;
    std::atomic<float>* bpmHostParam     = nullptr;
    std::atomic<float>* decaySyncParam   = nullptr;
    std::atomic<float>* wetHpfParam      = nullptr;
    std::atomic<float>* wetLpfParam      = nullptr;
    std::atomic<float>* wetMidParam      = nullptr;
    std::atomic<float>* wetMidFreqParam  = nullptr;
    std::atomic<float>* erAmountParam    = nullptr;
    std::atomic<float>* freezeParam      = nullptr;
    std::atomic<float>* duckModeParam    = nullptr;
    std::atomic<float>* lrDelayParam     = nullptr;
    // Audit fix (P1): gate/ducker trigger source (0 = Internal dry
    // input, 1 = External sidechain bus, channels 3/4). Appended at
    // the end of the layout; existing parameter order is unchanged.
    std::atomic<float>* trigSourceParam  = nullptr;
    // v1.6.2 parameters (appended; existing parameter order is unchanged)
    std::atomic<float>* nonlinHoldParam = nullptr;
    std::atomic<float>* erSourceParam   = nullptr;
    std::atomic<float>* lofiStepsParam  = nullptr;
    // v1.6.2 parameters, phase C (appended; existing parameter order is unchanged)
    std::atomic<float>* decayRateParam  = nullptr;
    std::atomic<float>* mixLawParam     = nullptr;

    // 5.0 ms SmoothedValues for continuous parameters
    juce::SmoothedValue<float> sizeSmooth;
    juce::SmoothedValue<float> decaySmooth;
    juce::SmoothedValue<float> predelaySmooth;
    juce::SmoothedValue<float> dampingSmooth;
    juce::SmoothedValue<float> inHpfSmooth;
    juce::SmoothedValue<float> inLpfSmooth;
    juce::SmoothedValue<float> gateThreshSmooth;
    juce::SmoothedValue<float> gateHoldSmooth;
    juce::SmoothedValue<float> gateRelSmooth;
    juce::SmoothedValue<float> duckAmountSmooth;
    juce::SmoothedValue<float> widthSmooth;
    juce::SmoothedValue<float> mixSmooth;
    juce::SmoothedValue<float> modDepthSmooth;
    juce::SmoothedValue<float> shimAmountSmooth;
    // v1.3.2 (M1 fix): the Manual BPM smoother is gone. BPM is only used to
    // derive block-constant sync values (pre-delay / decay / hold), so the
    // raw parameter value is read directly in processBlock instead of being
    // advanced one sample per block through a 5 ms SmoothedValue, which
    // made manual BPM changes take ~240 blocks (~2.6 s at 512 samples)
    // to reach the FDN path.
    juce::SmoothedValue<float> wetHpfSmooth;
    juce::SmoothedValue<float> wetLpfSmooth;
    juce::SmoothedValue<float> wetMidSmooth;
    juce::SmoothedValue<float> wetMidFreqSmooth;
    juce::SmoothedValue<float> erAmountSmooth;
    juce::SmoothedValue<float> lrDelaySmooth;
    juce::SmoothedValue<float> outGainSmooth;

    // DSP engines
    sdverb::FdnReverb reverbEngine;
    sdverb::GateDucker gateDucker;

    // v1.3.0 wet-path DSP (shared by FDN/Schroeder and CONV via processPostCore)
    sdverb::WetEq wetEq;
    sdverb::EarlyReflections earlyRefl;
    sdverb::WetDelayLR wetDelay;

    // Convolution engine (CONV mode, zero latency)
    juce::dsp::Convolution convolution;
    juce::AudioBuffer<float> convInBuffer;
    juce::AudioBuffer<float> convOutBuffer;
    int convBufferSize = 1024;
    sdverb::ConvWetPost convWetPost;

    // Convolution IR source: the loaded user file (if any), or nothing
    // (built-in generated IRs are used instead). The effective IR handed to
    // the convolver is derived from this source by trimming (Size),
    // reversing (ir_reverse) and an exponential fade (Decay).
    //
    // irLock guards every member in this block (irSourceBuffer,
    // irSourceSampleRate, userIrPath, the lastApplied* values,
    // convIrLoaded and the built-in IR cache). setStateInformation()
    // may be called from a thread other than the message thread while
    // the 15 Hz timer rebuilds the IR or the editor reads the display
    // name, so all accesses go through this lock. processBlock() never
    // touches these members, so the lock can never block the audio
    // thread. It is only held for snapshots / assignments, never
    // across file I/O, IR processing or host notification.
    mutable juce::CriticalSection irLock;
    juce::AudioBuffer<float> irSourceBuffer;
    double irSourceSampleRate = 44100.0;
    juce::String userIrPath;
    // Audit fix (P0): path of the saved user IR file that was missing
    // at load time (irLock-guarded, like userIrPath). Empty when no
    // file is missing; userIrMissingAtomic mirrors whether it is set,
    // so the editor can poll it without taking the lock.
    juce::String missingIrPath;
    std::atomic<bool> userIrMissingAtomic { false };
    std::atomic<int> irSourceGeneration { 0 };

    // Last values the convolution IR was built from (timer no-op check)
    int lastAppliedIrSelect = -1;
    bool lastAppliedIrReverse = false;
    float lastAppliedConvSize = -1.0f;
    float lastAppliedConvDecay = -1.0f;
    double lastAppliedConvSampleRate = -1.0;
    int lastAppliedIrGeneration = -1;
    bool convIrLoaded = false;

    // v1.3.1 built-in IR cache (one buffer per IR, per sample rate)
    juce::AudioBuffer<float> builtInIrCache[3];
    double builtInIrCacheSampleRate = -1.0;

    // v1.3.1 Freeze tail exhaustion: the frozen tail is held at a 30 s
    // decay, so it eventually falls below -90 dBFS; from then on the core
    // is skipped until Freeze is switched off (or the algorithm changes).
    bool freezeExhausted = false;
    int freezeSilentCounter = 0;

    // Host-bypass transition tracking: true between the first
    // processBlockBypassed() call and the next processBlock()
    // call. The DSP state reset runs once the bypass fade-out has
    // finished, not on entry (see processBlockBypassed()).
    bool wasBypassed = false;

    // Host-bypass tail fade-out (audit fix P1): samples left in the
    // fade (kBypassFadeMs at the sample rate) and the total fade
    // length, for the linear fade gain. Set on bypass entry,
    // counted down by processBypassFade(), cleared by
    // resetDspState() and by processBlock() (un-bypass mid-fade
    // resumes the live tail, so no fade state may leak into
    // normal processing).
    static constexpr int kBypassFadeMs = 100;
    int bypassFadeRemaining = 0;
    int bypassFadeTotal = 1;
    // True after prepareToPlay() until releaseResources(): the
    // delay lines are allocated and a fade has a tail to play.
    // A bypass before any prepareToPlay() resets at once instead.
    bool dspPrepared = false;

    // Downsampling & GUI state communication
    sdverb::ScopeFifo scopeFifo;
    int scopeSamplesPerPoint = 352;
    int scopeSampleCounter = 0;
    float scopeMaxDry = 0.0f;
    float scopeMaxWet = 0.0f;
    float scopeMinDuck = 1.0f;

    int silentSampleCounter = 0;
    int silentThresholdSamples = 44100;

    std::atomic<int> gateStateAtomic { static_cast<int>(sdverb::GateDucker::GateState::Bypass) };
    std::atomic<float> duckGainAtomic { 1.0f };
    std::atomic<bool> outLimActiveAtomic { false };
    std::atomic<bool> audioSilentAtomic { false };
    std::atomic<double> lastBpmAtomic { 120.0 };
    std::atomic<int> currentProgramAtomic { 0 };
    // v1.6.2 (F2): shimmer skip flag / effective gain, mirrored
    // from the FDN core at the end of each processBlock for the editor.
    std::atomic<bool> shimSkippedAtomic { false };
    std::atomic<float> effectiveShimGainAtomic { 0.0f };
    // v1.6.2 (F5): External trigger with no sidechain connected
    // (the detector fell back to the dry input). Mirrored from
    // processBlock for the editor; cleared by resetDspState.
    std::atomic<bool> extTrigFallbackAtomic { false };

    // v1.6.2 (F4): the algorithm actually running in the core, and
    // the topology-change crossfade around it. Same-family FDN
    // switches never reach this state machine: the engine keeps
    // the tail and glides the read positions (see FdnReverb).
    // A topology change (FDN <-> Schroeder <-> CONV) fades the wet
    // out over kAlgoFadeMs with an equal-power curve, swaps and
    // resets the core at the next block boundary, then fades the
    // new core in over the same time. The dry signal is never
    // touched by the fade.
    static constexpr int kAlgoFadeMs = 8;
    int currentAlgoIdx = 0;
    enum class AlgoFadeState { None, FadingOut, FadingIn };
    AlgoFadeState algoFadeState = AlgoFadeState::None;
    int algoFadeRemaining = 0;
    int algoFadeTotal = 1;
    int pendingAlgoIdx = -1;

    // v1.6.2 (F10): scratch right channel for mono output (the
    // stereo mix is computed, then folded to 0.5 * (L + R) after
    // the output stage). Sized in prepareToPlay like the
    // convolution buffers (and to 1024 samples in the constructor,
    // so an unprepared block cannot run without one); also the
    // bypass-fade right channel when the output is mono.
    juce::AudioBuffer<float> monoScratchBuffer;

    // v1.4.0 output limiter (stereo-linked, soft): ceiling -0.2 dBFS.
    // Gain reduction is smoothed (1 ms attack / 100 ms release) and a
    // hard clamp guarantees no sample exceeds the ceiling.
    static constexpr float kOutCeilingDb = -0.2f;
    float outLimGain = 1.0f;
    float outLimAttackAlpha = 0.99f;
    float outLimReleaseAlpha = 0.999f;
    // Linear ceiling, computed once in prepareToPlay (the per-sample
    // path must not call std::pow: two powf calls per sample cost
    // ~28 ms per 10 s of audio, measured 2026-12-08).
    float outLimCeilingLin = 1.0f;
    float lastOutGainDb = -999.0f;
    float cachedOutGainLin = 1.0f;
    float lastMixEqPowM = -1.0f;
    float cachedEqPowDry = 1.0f;
    float cachedEqPowWet = 0.0f;

    // A/B slots (persisted since schemaVersion 2) and Mix lock.
    // abLock guards abSlotA/abSlotB snapshots across message/state
    // restore calls (never touched on the audio thread).
    mutable juce::CriticalSection abLock;
    juce::ValueTree abSlotA;
    juce::ValueTree abSlotB;
    std::atomic<int> abActiveSlot { 0 };
    std::atomic<bool> mixLockAtomic { false };

    // v1.5.0 Tail modes (Swell / Nonlin): zero-latency wet-envelope
    // shaping, applied to the Wet signal after the core (ER / WetEq)
    // and before the gate / width / mix post-core. Normal mode is a
    // straight pass-through (gain 1.0, no per-sample work). Swell
    // suppresses the wet while dry input is active and swells it up
    // (~150 ms) after the dry stops, using the tail already in the
    // core — no lookahead buffer, so latency stays 0. Nonlin holds the
    // wet at full level for nonlin_hold_ms after the dry stops,
    // then cuts it fast (~40 ms); it is triggered by dry activity
    // ending, not by a level threshold, so it differs from the Gate
    // (user threshold / hold / release on the wet) and works with the
    // Gate off. v1.6.2 (F1): the hold time is the nonlin_hold_ms
    // parameter (default 320 ms = 40% of the 0.8 s default Decay),
    // no longer tied to Decay. All gains slew with one-pole
    // smoothing to avoid clicks.
    float tailDryEnv = 0.0f;
    float tailDryEnvReleaseAlpha = 0.999f; // dry envelope, 50 ms release
    float tailGain = 1.0f;
    float tailGainFastAlpha = 0.999f;      // 5 ms (open / close fast)
    float tailGainSwellAlpha = 0.999f;     // 150 ms (Swell swell up)
    float tailGainCutAlpha = 0.999f;       // 40 ms (Nonlin cut)
    int tailSamplesSinceDryEnd = 1 << 24;
    // Previous block's tail_mode (-1 = none yet). processBlock resets
    // the three state variables above whenever the mode changes, so
    // re-enabling Swell / Nonlin never resumes from stale state
    // left over from an earlier engagement.
    int lastTailMode = -1;

    // Returns the Tail-mode wet gain for this sample (1.0 in Normal
    // mode). Must be called once per sample, in order, for both paths.
    // nonlinHoldMs is the NONLIN hold time in milliseconds (v1.6.2, F1).
    float updateTailModeGain(float dryL, float dryR, float nonlinHoldMs, int tailMode, double sampleRate);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SDVerbAudioProcessor)
};
