#include "Activity.h"
#include <juce_core/juce_core.h>
#if JUCE_MAC
 #include <CoreGraphics/CoreGraphics.h>
#elif JUCE_WINDOWS
 #include <windows.h>
#endif

namespace hours {
double secondsSinceLastInput() {
#if JUCE_MAC
    return CGEventSourceSecondsSinceLastEventType(kCGEventSourceStateCombinedSessionState, kCGAnyInputEventType);
#elif JUCE_WINDOWS
    LASTINPUTINFO li { sizeof(LASTINPUTINFO), 0 };
    return GetLastInputInfo(&li) ? (GetTickCount() - li.dwTime) / 1000.0 : 0.0;
#else
    return 0.0;   // unknown: treat the user as active
#endif
}
} // namespace hours
