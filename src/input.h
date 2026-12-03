#pragma once

// Turns controller rays into Windows mouse input. The real Windows cursor is moved, and since the
// capture includes the cursor, what you see in VR is the actual Windows pointer.
//
//   trigger                 left click / drag
//   B / Y                   right click
//   stick                   scroll (vertical + horizontal)
//   grip + stick up/down    scale all screens together (the panel slider does the same)
//   grip + stick left/right move screens closer / farther
//
// The hand that last pulled its trigger is the active hand. It only drives the cursor while it
// "owns" it: moving the physical mouse hands the cursor back to the mouse, and the controller
// takes it again once it is moved noticeably or clicks.
//
// Rays that land on the control panel don't touch Windows; the overlay handles those via HandRay.

#include <windows.h>

#include <functional>
#include <vector>

#include "PVR.h"
#include "layout.h"

namespace pd {

struct ScreenTarget {
    Pose pose;  // world (tracking) space
    float widthM = 0;
    float heightM = 0;
    MonitorRect rect;
};

struct PanelTarget {
    int id = 0;  // which UI panel (the overlay assigns these)
    bool enabled = false;
    Pose pose;  // world space
    float widthM = 0;
    float heightM = 0;
};

struct LayoutAdjust {
    float scaleRate = 0;     // -1..1, from grip + stick Y
    float distanceRate = 0;  // -1..1, from grip + stick X
    bool active() const { return scaleRate != 0 || distanceRate != 0; }
};

// Per-hand state for the laser renderer and the panel.
struct HandRay {
    bool tracked = false;
    Vec3 origin, dir;              // world space
    Quat orientation;              // controller orientation (without the pointer pitch offset)
    bool hit = false;              // ray hits a screen
    bool onPanel = false;          // ray hits a UI panel (in front of the screens)
    int panelId = -1;              // which one, when onPanel
    Vec3 point;                    // hit point on the screen or panel
    float pixelX = 0, pixelY = 0;  // desktop pixel under the ray when hit
    float panelU = 0, panelV = 0;  // 0..1 across the panel when onPanel
    bool active = false;           // the hand that drives the cursor
    bool ownsCursor = false;       // active hand currently has the cursor (not the physical mouse)
    bool pressed = false;          // trigger held
    bool triggerPressed = false;   // trigger went down this frame
    bool triggerReleased = false;  // trigger went up this frame
};

class PointerInput {
public:
    void configure(float pitchDeg, float smoothing);

    LayoutAdjust update(const pvrTrackingState& tracking, const pvrInputState& input,
                        const std::vector<ScreenTarget>& screens, const std::vector<PanelTarget>& panels, float dt,
                        const std::function<void(int hand)>& haptic);

    const HandRay& ray(int hand) const { return m_rays[hand]; }

    // Release held mouse buttons and give the cursor back to the mouse, e.g. when the overlay hides.
    void releaseAll();

private:
    HandRay castRay(int hand, const pvrTrackingState& tracking, const std::vector<ScreenTarget>& screens,
                    const std::vector<PanelTarget>& panels) const;
    void updateOwnership(const HandRay& active, bool clickPressed);

    Quat m_pitchOffset;
    float m_smoothing = 0.5f;
    int m_activeHand = 1;
    HandRay m_rays[2];
    bool m_triggerHeld[2] = {};
    bool m_secondaryHeld[2] = {};
    bool m_leftDown = false;
    bool m_rightDown = false;

    bool m_ownsCursor = false;
    bool m_haveIdleDir = false;
    Vec3 m_idleDir;  // active ray direction when the mouse took over; moving away from it reclaims

    bool m_haveSmoothed = false;
    float m_smoothX = 0, m_smoothY = 0;
    POINT m_lastSet{LONG_MIN, LONG_MIN};
    bool m_cursorBlocked = false;  // SetCursorPos is failing (logged once per episode)
    float m_wheelAccum = 0, m_hwheelAccum = 0;
};

}  // namespace pd
