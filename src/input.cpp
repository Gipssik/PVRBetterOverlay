#include "input.h"

#include <algorithm>
#include <cmath>
#include <climits>
#include <cstdlib>
#include <string>

#include "log.h"

namespace pd {

namespace {
constexpr float kTriggerPress = 0.75f;
constexpr float kTriggerRelease = 0.35f;
constexpr float kGripPress = 0.6f;
constexpr float kStickDeadzone = 0.2f;
constexpr float kWheelUnitsPerSecond = 1200.0f;  // full deflection = 10 notches/s
constexpr float kWheelChunk = 30.0f;             // send fractional notches (smooth scroll)
constexpr float kJumpResetPixels = 250.0f;       // don't smooth across big jumps (e.g. between screens)
constexpr long kForeignMoveTolerance = 2;        // px; cursor moved by something other than us
const float kReclaimCos = std::cos(degToRad(4.0f));  // controller must turn this far to take the cursor back

// Click or drag. Pulling or letting go of the trigger turns the controller a little, and few hands keep still
// between a press and a release, so the aim is taken from before the pull and the cursor holds still for a while.
constexpr float kTriggerRest = 0.12f;      // below this the finger is off the trigger (or resting on it)
constexpr double kPullWindowS = 0.4;       // a pull that took longer than this isn't one movement: aim just before it
constexpr double kSettleS = 0.04;          // ... that long before the press (also for buttons with no travel)
const float kRewindCos = std::cos(degToRad(6.0f));      // further than this from the aim before: take the aim now
constexpr double kQuickClickS = 0.25;      // a press this short is a click while the hand turns less than ...
const float kQuickSlopCos = std::cos(degToRad(5.0f));
const float kSlopCos = std::cos(degToRad(1.5f));        // ... after it, turning this far starts a drag
// A second click lands on the first one if it's a double click: soon after it and this close. A slower one may as well
// be a correction of a near miss (which takes half a second or so), so by then only a hand that kept still counts.
constexpr double kFastDoubleClickS = 0.35;  // press to press
const float kDoubleClickCos = std::cos(degToRad(0.8f));
const float kSlowDoubleClickCos = std::cos(degToRad(0.2f));

std::wstring foregroundProcessName() {
    DWORD pid = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &pid);
    std::wstring name = L"?";
    if (HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) {
        wchar_t path[MAX_PATH];
        DWORD size = MAX_PATH;
        if (QueryFullProcessImageNameW(p, 0, path, &size)) {
            name = path;
            name = name.substr(name.find_last_of(L'\\') + 1);
        }
        CloseHandle(p);
    }
    return name;
}

float applyDeadzone(float v) {
    if (std::fabs(v) < kStickDeadzone) return 0;
    return (v - std::copysign(kStickDeadzone, v)) / (1 - kStickDeadzone);
}

bool gripHeld(const pvrInputState& input, int h) {
    return input.Grip[h] > kGripPress || (input.HandButtons[h] & pvrButton_Grip) != 0;
}

Vec3 toVec(const pvrVector3f& v) { return {v.x, v.y, v.z}; }
Quat toQuat(const pvrQuatf& q) { return {q.x, q.y, q.z, q.w}; }
}  // namespace

static_assert(button::kMenu == pvrButton_ApplicationMenu && button::kGrip == pvrButton_Grip &&
              button::kTouchPad == pvrButton_TouchPad && button::kStick == pvrButton_JoyStick && button::kB == pvrButton_B);

static_assert(kTrackingStyleLighthouse == pvrHmdTrackingStyle_Lighthouse);

void adaptInput(ControllerAdapter& adapter, ControllerKind kind, int hand, pvrInputState& input) {
    HandInput raw;
    raw.buttons = input.HandButtons[hand];
    raw.trigger = input.Trigger[hand];
    raw.grip = input.Grip[hand];
    raw.gripForce = input.GripForce[hand];
    raw.stickX = input.JoyStick[hand].x;
    raw.stickY = input.JoyStick[hand].y;
    raw.padX = input.TouchPad[hand].x;
    raw.padY = input.TouchPad[hand].y;
    const HandInput out = adapter.adapt(kind, raw);
    input.HandButtons[hand] = out.buttons;
    input.Grip[hand] = out.grip;
    input.JoyStick[hand] = {out.stickX, out.stickY};
}

void MouseOutput::send(DWORD flags, int data) {
    INPUT in{};
    in.type = INPUT_MOUSE;
    in.mi.dwFlags = flags;
    in.mi.mouseData = static_cast<DWORD>(data);
    SendInput(1, &in, sizeof in);
}

bool MouseOutput::setPos(POINT pt) { return SetCursorPos(pt.x, pt.y) != 0; }

bool MouseOutput::getPos(POINT& pt) { return GetCursorPos(&pt) != 0; }

void PointerInput::configure(float pitchDeg, float smoothing) {
    m_pitchOffset = quatFromAxisAngle({1, 0, 0}, degToRad(pitchDeg));
    m_smoothing = std::clamp(smoothing, 0.0f, 0.95f);
}

HandRay PointerInput::castRay(int hand, const pvrTrackingState& tracking, const std::vector<ScreenTarget>& screens,
                              const std::vector<PanelTarget>& panels) const {
    HandRay r;
    const pvrPoseStatef& state = tracking.HandPoses[hand];
    if ((state.StatusFlags & pvrStatus_OrientationTracked) == 0) {
        return r;
    }
    r.tracked = true;
    r.gaze = hand == m_gazeHand;
    r.hand = {toQuat(state.ThePose.Orientation), toVec(state.ThePose.Position)};
    // The gaze is the head's own pose: no controller's aim offset, no laser tilt.
    const Pose ray = r.gaze ? r.hand : compose(r.hand, m_rayOffset[hand]);
    r.origin = ray.position;
    r.dir = rotate(r.gaze ? ray.orientation : ray.orientation * m_pitchOffset, {0, 0, -1});

    // What's drawn on top wins (the higher layer), then the nearer of the same layer.
    float bestT = 1e9f;
    int bestLayer = INT_MIN;
    auto better = [&](int layer, float t) { return layer > bestLayer || (layer == bestLayer && t < bestT); };
    float t, u, v;
    for (const auto& s : screens) {
        if (!rayQuad(r.origin, r.dir, s.pose, s.widthM, s.heightM, t, u, v)) continue;
        if (!better(s.layer, t) || u < 0 || u > 1 || v < 0 || v > 1) continue;
        bestT = t;
        bestLayer = s.layer;
        r.hit = true;
        r.point = r.origin + r.dir * t;
        r.pixelX = std::min(s.rect.left + u * s.rect.width(), static_cast<float>(s.rect.right - 1));
        r.pixelY = std::min(s.rect.top + v * s.rect.height(), static_cast<float>(s.rect.bottom - 1));
        r.window = s.window;
    }
    // Panels are drawn over the screens (and the toolbar, sheet and keyboard over the windows too).
    for (const auto& panel : panels) {
        if (!panel.enabled || !rayQuad(r.origin, r.dir, panel.pose, panel.widthM, panel.heightM, t, u, v)) continue;
        if (!better(panel.layer, t) || u < 0 || u > 1 || v < 0 || v > 1) continue;
        bestT = t;
        bestLayer = panel.layer;
        r.hit = false;
        r.window = -1;
        r.onPanel = true;
        r.panelId = panel.id;
        r.point = r.origin + r.dir * t;
        r.panelU = u;
        r.panelV = v;
    }
    return r;
}

void PointerInput::record(int hand) {
    const HandRay& r = m_rays[hand];
    Sample& s = m_history[hand][m_historyNext[hand]];
    s = {m_now, r.dir, r.hit, r.window, r.pixelX, r.pixelY, r.onPanel, r.panelId, r.panelU, r.panelV};
    if (!r.tracked) s.hit = s.onPanel = false;
    m_historyNext[hand] = (m_historyNext[hand] + 1) % kHistory;
    m_historyCount[hand] = std::min(m_historyCount[hand] + 1, kHistory);
}

const PointerInput::Sample* PointerInput::sampleAt(int hand, double time) const {
    // Newest first: the last sample at or before `time`, else the oldest there is.
    const Sample* found = nullptr;
    for (int i = 1; i <= m_historyCount[hand]; ++i) {
        const Sample& s = m_history[hand][(m_historyNext[hand] - i + kHistory) % kHistory];
        found = &s;
        if (s.time <= time) break;
    }
    return found;
}

const PointerInput::Sample* PointerInput::rewind(int hand, double time) {
    HandRay& r = m_rays[hand];
    const Sample* s = sampleAt(hand, time);
    if (!s || !r.tracked || dot(s->dir, r.dir) < kRewindCos) return nullptr;
    if (r.hit && s->hit && s->window == r.window) {
        r.pixelX = s->pixelX;
        r.pixelY = s->pixelY;
        return s;
    }
    if (r.onPanel && s->onPanel && s->panelId == r.panelId) {
        r.panelU = s->panelU;
        r.panelV = s->panelV;
        return s;
    }
    return nullptr;
}

void PointerInput::updateOwnership(const HandRay& active, bool clickPressed) {
    // Did the physical mouse (or anything else) move the cursor since we last placed it?
    if (m_ownsCursor && m_lastSet.x != LONG_MIN) {
        POINT cur{};
        if (m_mouse->getPos(cur) &&
            (std::labs(cur.x - m_lastSet.x) > kForeignMoveTolerance || std::labs(cur.y - m_lastSet.y) > kForeignMoveTolerance)) {
            m_ownsCursor = false;
            m_haveIdleDir = false;
        }
    }
    if (m_ownsCursor || !active.tracked) return;

    if (!m_haveIdleDir) {
        m_idleDir = active.dir;
        m_haveIdleDir = true;
    }
    if ((clickPressed && active.hit) || dot(active.dir, m_idleDir) < kReclaimCos) {
        m_ownsCursor = true;
        m_haveSmoothed = false;
    }
}

LayoutAdjust PointerInput::update(const pvrTrackingState& tracking, const pvrInputState& input,
                                  const std::vector<ScreenTarget>& screens, const std::vector<PanelTarget>& panels,
                                  float dt, const std::function<void(int hand)>& haptic) {
    LayoutAdjust adjust;
    m_now += dt;

    bool triggerPressed[2], triggerReleased[2];
    float rawX[2], rawY[2];  // the ray's pixel this frame, before a press or release rewinds it
    const Sample* rewound[2] = {};
    for (int h = 0; h < 2; ++h) {
        m_rays[h] = castRay(h, tracking, screens, panels);
        record(h);
        rawX[h] = m_rays[h].pixelX;
        rawY[h] = m_rays[h].pixelY;

        const float trigger = input.Trigger[h];
        if (trigger <= kTriggerRest) {
            m_triggerTouched[h] = false;
        } else if (!m_triggerTouched[h]) {
            m_triggerTouched[h] = true;
            m_triggerLow[h] = trigger;
            m_pullStart[h] = m_now;
        } else if (!m_triggerHeld[h] && trigger <= m_triggerLow[h]) {
            // Still going down, or only partly let go since the last click: the next pull starts here.
            m_triggerLow[h] = trigger;
            m_pullStart[h] = m_now;
        }
        const bool held = m_triggerHeld[h] ? trigger > kTriggerRelease : trigger > kTriggerPress;
        triggerPressed[h] = held && !m_triggerHeld[h];
        triggerReleased[h] = !held && m_triggerHeld[h];
        m_triggerHeld[h] = held;
        if (triggerPressed[h]) {
            // Aim from when this pull started, if it was one quick movement.
            const double pull = m_now - m_pullStart[h] <= kPullWindowS ? m_pullStart[h] : m_now;
            rewound[h] = rewind(h, std::min(pull, m_now - kSettleS));
        } else if (triggerReleased[h]) {
            m_triggerLow[h] = trigger;
            m_pullStart[h] = m_now;
            // Aim from just before the finger started letting go.
            const double firm = m_now - m_lastFirm[h] <= kPullWindowS ? m_lastFirm[h] : m_now;
            rewound[h] = rewind(h, std::min(firm, m_now - kSettleS));
        }
        if (held && trigger > kTriggerPress) m_lastFirm[h] = m_now;
        if (triggerPressed[h] && h != m_activeHand && !m_leftDown) {
            m_activeHand = h;
            m_haveSmoothed = false;
            m_haveIdleDir = false;
        }

        // Grip + stick on either hand adjusts the whole layout.
        if (gripHeld(input, h) && !m_busy[h]) {
            adjust.scaleRate += applyDeadzone(input.JoyStick[h].y);
            adjust.distanceRate += applyDeadzone(input.JoyStick[h].x);
        }
    }

    const int h = m_activeHand;
    const HandRay& ray = m_rays[h];
    const bool busy = m_busy[h];
    const bool grip = gripHeld(input, h);
    const bool secondary = (input.HandButtons[h] & pvrButton_B) != 0;
    const bool secondaryPressed = secondary && !m_secondaryHeld[h];
    // Grip + trigger grabs windows instead of clicking.
    const bool click = triggerPressed[h] && !grip && !busy;
    // Clicking with the controller takes the cursor back first, so clicks land where the laser points.
    if (!busy) updateOwnership(ray, click || secondaryPressed);
    // A window shown in VR may be covered on the desktop, and an administrator window in front blocks all our
    // input: let the overlay sort out the foreground before input goes out.
    // Where the cursor goes: the laser (smoothed), or the press point while the button holds it.
    auto cursorTarget = [&] {
        return m_locked ? POINT{std::lround(m_lockX), std::lround(m_lockY)} : POINT{std::lround(m_smoothX), std::lround(m_smoothY)};
    };
    auto toWindow = [&] {
        if (m_beforeInput) m_beforeInput(ray);
        // The cursor may have stayed put meanwhile (Windows refuses to move it while an administrator window is
        // in front): put it under the laser now, so the click lands there.
        if (!m_ownsCursor || (!m_haveSmoothed && !m_locked)) return;
        const POINT pt = cursorTarget();
        POINT cursor{};
        if (m_mouse->getPos(cursor) && (cursor.x != pt.x || cursor.y != pt.y) && m_mouse->setPos(pt)) {
            m_lastSet = pt;
            if (m_cursorBlocked) LOG("pointer: cursor moves again");
            m_cursorBlocked = false;
        }
    };

    // The press point holds the cursor until the hand turns past the slop (wider for a quick click): then it's a
    // drag from there, and the cursor catches up with the laser.
    if (m_leftDown && m_locked) {
        const float slop = m_now - m_lockTime < kQuickClickS ? kQuickSlopCos : kSlopCos;
        if (ray.tracked && dot(ray.dir, m_lockDir) < slop) {
            m_locked = false;
            m_dragging = true;
            m_smoothX = m_lockX;
            m_smoothY = m_lockY;
            m_haveSmoothed = true;
        }
    }

    // The gaze moves the cursor only while it clicks or drags.
    const bool cursorFollows = h != m_gazeHand || m_triggerHeld[h];
    if (m_ownsCursor && ray.hit && !busy && cursorFollows) {
        const float jump = std::hypot(rawX[h] - m_smoothX, rawY[h] - m_smoothY);
        if (!m_haveSmoothed || jump > kJumpResetPixels) {
            m_smoothX = rawX[h];
            m_smoothY = rawY[h];
            m_haveSmoothed = true;
        } else {
            const float a = 1.0f - m_smoothing;
            m_smoothX += (rawX[h] - m_smoothX) * a;
            m_smoothY += (rawY[h] - m_smoothY) * a;
        }
    }
    if (m_ownsCursor && (ray.hit || m_locked) && !busy && cursorFollows && (m_haveSmoothed || m_locked)) {
        const POINT pt = cursorTarget();
        if (pt.x != m_lastSet.x || pt.y != m_lastSet.y) {
            if (m_mouse->setPos(pt)) {
                m_lastSet = pt;
                if (m_cursorBlocked) LOG("pointer: cursor moves again");
                m_cursorBlocked = false;
            } else if (!m_cursorBlocked) {
                // Windows refuses while an administrator window is in front (UIPI) or on the secure
                // desktop (UAC prompt, lock screen). Keep m_lastSet so this isn't mistaken for the
                // physical mouse taking over; retried every frame.
                m_cursorBlocked = true;
                LOG("pointer: Windows blocks moving the cursor (error %lu, foreground %ls)", GetLastError(),
                    foregroundProcessName().c_str());
            }
        }
    }

    if (click && ray.hit && !m_leftDown) {
        // The press point: the aim from before the pull (ray.pixelX/Y, rewound), or the cursor's aim now.
        m_lockX = rewound[h] ? ray.pixelX : (m_haveSmoothed ? m_smoothX : ray.pixelX);
        m_lockY = rewound[h] ? ray.pixelY : (m_haveSmoothed ? m_smoothY : ray.pixelY);
        m_lockDir = rewound[h] ? rewound[h]->dir : ray.dir;
        m_spotDir = m_lockDir;
        // The second click of a double click: the same spot, or Windows sees two single clicks.
        const double sinceLast = m_now - m_lastClickTime;
        if (sinceLast <= GetDoubleClickTime() / 1000.0 && ray.window == m_lastClickWindow &&
            dot(m_lockDir, m_lastClickDir) >= (sinceLast <= kFastDoubleClickS ? kDoubleClickCos : kSlowDoubleClickCos)) {
            m_lockX = m_lastClickX;
            m_lockY = m_lastClickY;
            m_spotDir = m_lastClickDir;  // where that spot is: a row of clicks can't carry it along with the hand
        }
        m_locked = true;
        m_dragging = false;
        m_lockWindow = ray.window;
        m_lockTime = m_now;
        toWindow();
        m_mouse->send(MOUSEEVENTF_LEFTDOWN, 0);
        m_leftDown = true;
        haptic(h);
    } else if (triggerReleased[h] && m_leftDown) {
        if (m_locked) {
            m_lastClickTime = m_lockTime;  // press to press, as Windows counts
            m_lastClickX = m_lockX;
            m_lastClickY = m_lockY;
            m_lastClickDir = m_spotDir;
            m_lastClickWindow = m_lockWindow;
        } else if (m_dragging && rewound[h] && m_ownsCursor && ray.hit) {
            // Drop where the laser was before letting go turned the controller.
            const POINT pt{std::lround(ray.pixelX), std::lround(ray.pixelY)};
            if (m_mouse->setPos(pt)) m_lastSet = pt;
        }
        m_mouse->send(MOUSEEVENTF_LEFTUP, 0);
        m_leftDown = false;
        m_locked = m_dragging = false;
    }

    if (secondaryPressed && ray.hit && !m_rightDown && !busy) {
        toWindow();
        m_mouse->send(MOUSEEVENTF_RIGHTDOWN, 0);
        m_rightDown = true;
        haptic(h);
    } else if (!secondary && m_rightDown) {
        m_mouse->send(MOUSEEVENTF_RIGHTUP, 0);
        m_rightDown = false;
    }
    m_secondaryHeld[h] = secondary;

    // Stick scrolls, unless grip is turning it into a layout control.
    if (!grip && ray.hit && !busy) {
        m_wheelAccum += applyDeadzone(input.JoyStick[h].y) * kWheelUnitsPerSecond * dt;
        m_hwheelAccum += applyDeadzone(input.JoyStick[h].x) * kWheelUnitsPerSecond * dt;
        if (std::fabs(m_wheelAccum) >= kWheelChunk || std::fabs(m_hwheelAccum) >= kWheelChunk) toWindow();
        if (std::fabs(m_wheelAccum) >= kWheelChunk) {
            const int amount = static_cast<int>(m_wheelAccum);
            m_mouse->send(MOUSEEVENTF_WHEEL, amount);
            m_wheelAccum -= static_cast<float>(amount);
        }
        if (std::fabs(m_hwheelAccum) >= kWheelChunk) {
            const int amount = static_cast<int>(m_hwheelAccum);
            m_mouse->send(MOUSEEVENTF_HWHEEL, amount);
            m_hwheelAccum -= static_cast<float>(amount);
        }
    } else {
        m_wheelAccum = m_hwheelAccum = 0;
    }

    for (int i = 0; i < 2; ++i) {
        m_rays[i].active = i == h;
        m_rays[i].ownsCursor = i == h && m_ownsCursor;
        m_rays[i].pressed = m_triggerHeld[i];
        m_rays[i].triggerPressed = triggerPressed[i];
        m_rays[i].triggerReleased = triggerReleased[i];
        m_rays[i].grip = gripHeld(input, i);
    }

    adjust.scaleRate = std::clamp(adjust.scaleRate, -1.0f, 1.0f);
    adjust.distanceRate = std::clamp(adjust.distanceRate, -1.0f, 1.0f);
    return adjust;
}

void PointerInput::setGazeHand(int hand) {
    if (hand == m_gazeHand) return;
    m_gazeHand = hand;
    if (hand >= 0 && !m_leftDown && !m_rightDown) {
        m_activeHand = hand;
        m_haveSmoothed = false;
        m_haveIdleDir = false;
    }
}

void PointerInput::releaseAll() {
    if (m_leftDown) {
        m_mouse->send(MOUSEEVENTF_LEFTUP, 0);
        m_leftDown = false;
    }
    m_locked = m_dragging = false;
    if (m_rightDown) {
        m_mouse->send(MOUSEEVENTF_RIGHTUP, 0);
        m_rightDown = false;
    }
    m_ownsCursor = false;
    m_haveIdleDir = false;
    m_haveSmoothed = false;
    m_wheelAccum = m_hwheelAccum = 0;
    m_rays[0] = m_rays[1] = HandRay{};
}

}  // namespace pd
