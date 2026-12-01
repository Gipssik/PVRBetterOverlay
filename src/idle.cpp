#include "idle.h"

#include <algorithm>
#include <cmath>

namespace pd {

namespace {
// Angle of the rotation taking a to b.
float angleBetween(Quat a, Quat b) {
    const float d = std::fabs(a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w);
    return 2.0f * std::acos(std::min(d, 1.0f));
}
}  // namespace

bool IdleMonitor::moved(const IdleSample& s) const {
    if (!m_haveReference) return false;
    if (s.orientationValid && angleBetween(m_refOrientation, s.orientation) > kRotationThresholdRad) return true;
    // Position only when tracked both now and at the reference: losing and regaining positional
    // tracking (dark room, headset face down) must not look like movement.
    if (s.positionValid && m_refHasPosition && length(s.position - m_refPosition) > kPositionThresholdM) return true;
    return false;
}

void IdleMonitor::rebase(const IdleSample& s) {
    if (s.orientationValid) {
        m_haveReference = true;
        m_refOrientation = s.orientation;
        m_refHasPosition = s.positionValid;
        m_refPosition = s.position;
    } else {
        m_haveReference = false;
    }
}

IdleMonitor::Action IdleMonitor::update(const IdleSample& s) {
    if (!m_started) {
        m_started = true;
        m_lastActivity = s.now;
        m_wasMounted = s.mounted;
        rebase(s);
    }

    const char* reason = nullptr;
    if (s.mounted && !m_wasMounted) {
        reason = "headset put on";
    } else if (s.userInput) {
        reason = "controller input";
    } else if (moved(s)) {
        reason = "headset moved";
    }
    m_wasMounted = s.mounted;

    if (reason) {
        m_lastActivity = s.now;
        rebase(s);
    } else if (!m_haveReference && s.orientationValid) {
        rebase(s);  // tracking came back: start measuring from here, without calling it activity
    } else if (s.positionValid && !m_refHasPosition) {
        // Positional tracking came back: keep the orientation reference, adopt the new position.
        m_refHasPosition = true;
        m_refPosition = s.position;
    }

    if (m_timeout <= 0) {
        if (m_screenOff) {
            m_screenOff = false;
            m_wakeReason = "screen-off disabled";
            return Action::ScreenOn;
        }
        return Action::None;
    }
    if (m_screenOff && reason) {
        m_screenOff = false;
        m_wakeReason = reason;
        return Action::ScreenOn;
    }
    if (!m_screenOff && s.now - m_lastActivity >= m_timeout) {
        m_screenOff = true;
        return Action::ScreenOff;
    }
    return Action::None;
}

}  // namespace pd
