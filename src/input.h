#pragma once

// Turns controller rays into Windows mouse input. The real Windows cursor is moved, and since the
// capture includes the cursor, what you see in VR is the actual Windows pointer.
//
//   trigger                 left click / drag
//   B / Y                   right click
//   stick                   scroll (vertical + horizontal)
//   grip + stick up/down    scale all screens together (the panel slider does the same)
//   grip + stick left/right move screens closer / farther
//   grip + trigger          no click: the overlay uses it to grab windows (HandRay::grip)
//
// The hand that last pulled its trigger is the active hand. It only drives the cursor while it
// "owns" it: moving the physical mouse hands the cursor back to the mouse, and the controller
// takes it again once it is moved noticeably or clicks.
//
// Rays that land on the control panel don't touch Windows; the overlay handles those via HandRay.
// Windows shown in VR are screen targets too, mapped to where the window is on the desktop; before a click
// or scroll lands on one, the window input handler brings it to the front (it may be covered on the desktop).

#include <windows.h>

#include <functional>
#include <vector>

#include "PVR.h"
#include "controllers.h"
#include "layout.h"

namespace pd {

struct ScreenTarget {
    Pose pose;  // world (tracking) space
    float widthM = 0;
    float heightM = 0;
    MonitorRect rect;  // desktop pixels it shows
    int window = -1;   // a window shown in VR (the overlay's index), or -1 for a monitor
    // Drawing order: the ray takes what's drawn on top where it points, not what's nearest (a window moved
    // behind the screens still shows over them). Nearest wins within a layer. Monitors 0, windows above.
    int layer = 0;
};

struct PanelTarget {
    int id = 0;  // which UI panel (the overlay assigns these)
    bool enabled = false;
    Pose pose;  // world space
    float widthM = 0;
    float heightM = 0;
    int layer = kUiLayer;  // drawing order, like ScreenTarget::layer: toolbar, sheet and keyboard are on top
    static constexpr int kUiLayer = 1 << 20;
};

struct LayoutAdjust {
    float scaleRate = 0;     // -1..1, from grip + stick Y
    float distanceRate = 0;  // -1..1, from grip + stick X
    bool active() const { return scaleRate != 0 || distanceRate != 0; }
};

// Per-hand state for the laser renderer and the panel.
struct HandRay {
    bool tracked = false;
    bool gaze = false;             // the head stands in for this hand (hands-free mode)
    Vec3 origin, dir;              // world space
    Pose hand;                     // the runtime's hand pose (for the model; the ray may start and point elsewhere)
    bool hit = false;              // ray hits a screen
    bool onPanel = false;          // ray hits a UI panel (in front of the screens)
    int panelId = -1;              // which one, when onPanel
    Vec3 point;                    // hit point on the screen or panel
    float pixelX = 0, pixelY = 0;  // desktop pixel under the ray when hit
    int window = -1;               // when hit: the window shown in VR it is on (-1 = a monitor)
    float panelU = 0, panelV = 0;  // 0..1 across the panel when onPanel
    bool active = false;           // the hand that drives the cursor
    bool ownsCursor = false;       // active hand currently has the cursor (not the physical mouse)
    bool pressed = false;          // trigger held
    bool triggerPressed = false;   // trigger went down this frame
    bool triggerReleased = false;  // trigger went up this frame
    bool grip = false;             // grip held
};

// Rewrites a hand's input as a Crystal controller would report it (see controllers.h).
void adaptInput(ControllerAdapter& adapter, ControllerKind kind, int hand, pvrInputState& input);

class PointerInput {
public:
    void configure(float pitchDeg, float smoothing);

    // What the hand holds: where its ray starts and points.
    void setController(int hand, ControllerKind kind) { m_rayOffset[hand] = controllerRayOffset(kind, hand); }

    LayoutAdjust update(const pvrTrackingState& tracking, const pvrInputState& input,
                        const std::vector<ScreenTarget>& screens, const std::vector<PanelTarget>& panels, float dt,
                        const std::function<void(int hand)>& haptic);

    const HandRay& ray(int hand) const { return m_rays[hand]; }

    // Release held mouse buttons and give the cursor back to the mouse, e.g. when the overlay hides.
    void releaseAll();

    // A busy hand (holding a window) neither moves the cursor, clicks, scrolls nor changes the layout.
    void setBusy(int hand, bool busy) { m_busy[hand] = busy; }
    // Called right before a click or scroll goes to the desktop (a monitor or a window shown in VR: ray.window),
    // to bring the right window to the front first. The cursor is put back under the laser afterwards.
    void setBeforeInputHandler(std::function<void(const HandRay&)> handler) { m_beforeInput = std::move(handler); }
    // Hands-free mode: this hand's pose is the head's (no laser tilt) and it drives the cursor; it moves the Windows
    // cursor only while its trigger is held (a click, a drag), so looking around leaves the mouse alone. -1 = none.
    void setGazeHand(int hand);
    int gazeHand() const { return m_gazeHand; }

private:
    HandRay castRay(int hand, const pvrTrackingState& tracking, const std::vector<ScreenTarget>& screens,
                    const std::vector<PanelTarget>& panels) const;
    void updateOwnership(const HandRay& active, bool clickPressed);

    Quat m_pitchOffset;
    Pose m_rayOffset[2];
    float m_smoothing = 0.5f;
    int m_activeHand = 1;
    int m_gazeHand = -1;
    HandRay m_rays[2];
    bool m_busy[2] = {};
    std::function<void(const HandRay&)> m_beforeInput;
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
