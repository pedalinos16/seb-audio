#pragma once
// Diagnostic log of what the ARA host hands to Align: ~/Library/Logs/SebAudio_Align.log (macOS),
// %LOCALAPPDATA%/SebAudio/Logs/SebAudio_Align.log (Windows), ~/.local/state/SebAudio_Align.log elsewhere.
// Thread-safe (juce::FileLogger locks), never called from the audio thread.
#include <juce_core/juce_core.h>

namespace align::ara {
inline juce::FileLogger& araLogger() {
#if JUCE_MAC
    static const auto file = juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile("Library/Logs/SebAudio_Align.log");
#elif JUCE_WINDOWS
    static const auto file = juce::File::getSpecialLocation(juce::File::windowsLocalAppData).getChildFile("SebAudio/Logs/SebAudio_Align.log");
#else
    static const auto file = juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile(".local/state/SebAudio_Align.log");
#endif
    static juce::FileLogger logger(file, "Align ARA log", 512 * 1024);
    return logger;
}
inline void araLog(const juce::String& s) { araLogger().logMessage(juce::Time::getCurrentTime().toString(false, true, true, true) + "  " + s); }
}
