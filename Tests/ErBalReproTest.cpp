// ER BAL 5.0% reproduction investigation (user report 2026-12-08).
//
// Screenshot showed ER BAL "5.0 %" while every other knob matched the
// Default (Init) preset (er_balance default 50.0%). This test checks
// every code path that can set er_balance and reports which ones can
// produce 5.0 from a default/preset/legacy-state start.
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <cmath>
#include <cstdlib>
#include <iostream>

#include "../Source/PluginProcessor.h"

namespace
{
void setParam(SDVerbAudioProcessor& proc, const char* id, float plainVal)
{
    auto* p = proc.getAPVTS().getParameter(id);
    if (p == nullptr)
    {
        std::cerr << "FAILED: unknown parameter " << id << std::endl;
        std::exit(1);
    }
    p->setValueNotifyingHost(p->convertTo0to1(plainVal));
}

float getPlain(SDVerbAudioProcessor& proc, const char* id)
{
    auto* p = proc.getAPVTS().getParameter(id);
    if (p == nullptr)
    {
        std::cerr << "FAILED: unknown parameter " << id << std::endl;
        std::exit(1);
    }
    return p->convertFrom0to1(p->getValue());
}

void checkNear(float actual, float expected, float tol, const char* what)
{
    if (std::abs(actual - expected) > tol)
    {
        std::cerr << "FAILED: " << what << " actual=" << actual
                  << " expected=" << expected << " tol=" << tol << std::endl;
        std::exit(1);
    }
}

juce::MemoryBlock saveState(SDVerbAudioProcessor& proc)
{
    juce::MemoryBlock mb;
    proc.getStateInformation(mb);
    return mb;
}

void loadState(SDVerbAudioProcessor& proc, const juce::MemoryBlock& mb)
{
    proc.setStateInformation(mb.getData(), static_cast<int>(mb.getSize()));
}
} // namespace

int main()
{
    // 1. Fresh instance: parameter default.
    {
        SDVerbAudioProcessor proc;
        std::cout << "fresh er_balance = " << getPlain(proc, "er_balance") << "\n";
        checkNear(getPlain(proc, "er_balance"), 50.0f, 0.02f, "fresh default");
    }

    // 2. Default (Init) preset, as shown in the screenshot's preset box.
    {
        SDVerbAudioProcessor proc;
        proc.setCurrentProgram(0);
        std::cout << "Default preset er_balance = " << getPlain(proc, "er_balance") << "\n";
        checkNear(getPlain(proc, "er_balance"), 50.0f, 0.02f, "Default preset");
        checkNear(getPlain(proc, "size"), 35.0f, 0.02f, "Default size");
        checkNear(getPlain(proc, "decay"), 0.80f, 0.02f, "Default decay");
        checkNear(getPlain(proc, "mix"), 30.0f, 0.02f, "Default mix");
        checkNear(getPlain(proc, "width"), 100.0f, 0.02f, "Default width");
        checkNear(getPlain(proc, "out_gain"), 0.0f, 0.02f, "Default out_gain");
        checkNear(getPlain(proc, "er_size"), 1.0f, 0.02f, "Default er_size");
    }

    // 3. State round-trip: a stored 5.0 restores as 5.0, a stored 50.0 as
    // 50.0. The knob text is a faithful read of the stored plain value.
    {
        SDVerbAudioProcessor proc;
        setParam(proc, "er_balance", 5.0f);
        SDVerbAudioProcessor proc2;
        loadState(proc2, saveState(proc));
        std::cout << "state saved at 5.0 restores as " << getPlain(proc2, "er_balance") << "\n";
        checkNear(getPlain(proc2, "er_balance"), 5.0f, 0.02f, "state 5.0 round-trip");

        setParam(proc, "er_balance", 50.0f);
        SDVerbAudioProcessor proc3;
        loadState(proc3, saveState(proc));
        std::cout << "state saved at 50.0 restores as " << getPlain(proc3, "er_balance") << "\n";
        checkNear(getPlain(proc3, "er_balance"), 50.0f, 0.02f, "state 50.0 round-trip");
    }

    // 4. Legacy (v1.3.2-style) state without the v1.4.0 parameters.
    {
        SDVerbAudioProcessor proc;
        setParam(proc, "er_balance", 80.0f);
        juce::MemoryBlock mb = saveState(proc);
        std::unique_ptr<juce::XmlElement> xml(
            juce::AudioProcessor::getXmlFromBinary(mb.getData(), static_cast<int>(mb.getSize())));
        if (xml == nullptr)
        {
            std::cerr << "FAILED: could not parse saved state\n";
            return 1;
        }
        static const char* kNewIds[] = { "duck_thresh", "duck_ratio", "duck_release", "out_gain",
                                         "out_limit", "er_balance", "er_size" };
        for (const char* id : kNewIds)
            if (auto* el = xml->getChildByAttribute("id", id))
                xml->removeChildElement(el, true);
        juce::MemoryBlock mb2;
        juce::AudioProcessor::copyXmlToBinary(*xml, mb2);
        SDVerbAudioProcessor proc2;
        loadState(proc2, mb2);
        std::cout << "legacy state (no er_balance entry) restores as "
                  << getPlain(proc2, "er_balance") << "\n";
        checkNear(getPlain(proc2, "er_balance"), 50.0f, 0.02f, "legacy default");
    }

    // 5. A/B slots store and recall whatever value was stored.
    {
        SDVerbAudioProcessor proc;
        setParam(proc, "er_balance", 50.0f);
        proc.storeAbSlot(0);
        setParam(proc, "er_balance", 5.0f);
        proc.recallAbSlot(0);
        std::cout << "A/B recall of slot stored at 50.0 = " << getPlain(proc, "er_balance") << "\n";
        checkNear(getPlain(proc, "er_balance"), 50.0f, 0.02f, "A/B recall 50");

        setParam(proc, "er_balance", 5.0f);
        proc.storeAbSlot(1);
        setParam(proc, "er_balance", 50.0f);
        proc.recallAbSlot(1);
        std::cout << "A/B recall of slot stored at 5.0 = " << getPlain(proc, "er_balance") << "\n";
        checkNear(getPlain(proc, "er_balance"), 5.0f, 0.02f, "A/B recall 5");
    }

    // 6. Host-side normalised value: REAPER automation / parameter entry
    // works in 0..1. 0.05 normalised is exactly 5.0 plain.
    {
        SDVerbAudioProcessor proc;
        auto* p = proc.getAPVTS().getParameter("er_balance");
        p->setValueNotifyingHost(0.05f);
        std::cout << "normalised 0.05 -> plain " << getPlain(proc, "er_balance") << "\n";
        checkNear(getPlain(proc, "er_balance"), 5.0f, 0.02f, "normalised 0.05");
    }

    // 7. Knob text formatter (PluginEditor.cpp): String(v, 1) + " %".
    {
        const juce::String at5 = juce::String(5.0, 1) + " %";
        const juce::String at50 = juce::String(50.0, 1) + " %";
        std::cout << "knob text at 5.0 = \"" << at5 << "\", at 50.0 = \"" << at50 << "\"\n";
        if (at5 != "5.0 %" || at50 != "50.0 %")
        {
            std::cerr << "FAILED: knob text format\n";
            return 1;
        }
    }

    std::cout << "ER BAL reproduction: no code path turns a default / "
                 "Default-preset / legacy-state value into 5.0.\n";
    return 0;
}
