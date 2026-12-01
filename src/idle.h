#pragma once

// Headset screen-off on inactivity.
//
// Pimax's own pi_overlay.exe owns this, not pi_server: after `screen_off_timeout_second` (runtime
// profile, 120 by default) without headset motion it sends pvr_setIntConfig("display_blank", 0), and
// pi_server turns the panels off ("setScreenState: 0") and enters standby a few minutes later. When the
// headset moves again it sends display_blank = 1. Replacing the overlay without doing this left the
// screens on forever (the server logs show no display_blank / standby since PVRBetterOverlay was installed).
//
// Like Pimax, this goes by motion, not by the proximity sensor: a headset set down on a desk can keep
// the sensor covered. Controller buttons and putting the headset on count as activity too.

#include "vrmath.h"

namespace pd {

struct IdleSample {
    double now = 0;                // seconds
    bool orientationValid = false;
    Quat orientation;
    bool positionValid = false;
    Vec3 position;
    bool userInput = false;        // a controller button, trigger or stick in use
    bool mounted = false;          // proximity sensor
};

class IdleMonitor {
public:
    enum class Action { None, ScreenOff, ScreenOn };

    // Movement that counts as activity. A worn headset exceeds this constantly; one lying on a desk
    // stays well inside it (tracking noise is a fraction of a degree / millimetres).
    static constexpr float kRotationThresholdRad = 1.5f * kPi / 180.0f;
    static constexpr float kPositionThresholdM = 0.015f;

    // timeoutSeconds <= 0 disables screen-off (and wakes the screen if this blanked it).
    void setTimeout(double timeoutSeconds) { m_timeout = timeoutSeconds; }
    double timeout() const { return m_timeout; }

    // Tell the monitor what the runtime's state is when it's known from elsewhere (e.g. at startup).
    void assumeScreenOff(bool off) { m_screenOff = off; }
    bool screenOff() const { return m_screenOff; }

    // Feed one sample; returns what to send to the runtime, if anything.
    Action update(const IdleSample& s);

    // Why the last ScreenOn happened (for the log).
    const char* lastWakeReason() const { return m_wakeReason; }

private:
    bool moved(const IdleSample& s) const;
    void rebase(const IdleSample& s);

    double m_timeout = 120;
    bool m_started = false;
    double m_lastActivity = 0;
    bool m_haveReference = false;
    bool m_refHasPosition = false;
    Quat m_refOrientation;
    Vec3 m_refPosition;
    bool m_wasMounted = false;
    bool m_screenOff = false;
    const char* m_wakeReason = "";
};

}  // namespace pd
