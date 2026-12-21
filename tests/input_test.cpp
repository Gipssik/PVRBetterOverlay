// Clicks and drags with a hand that moves: a fake mouse records what PointerInput sends, for a controller
// turned by yaw in front of one 2560x1440 screen 1.4 m away (1 degree is about 42 px there).
#include <cmath>
#include <cstdio>
#include <vector>

#include "input.h"

using namespace pd;

static int g_failures = 0;

#define CHECK(cond)                                                    \
    do {                                                               \
        if (!(cond)) {                                                 \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++g_failures;                                              \
        }                                                              \
    } while (0)

namespace {

struct Event {
    DWORD flags;
    POINT at;
    int movesBefore;  // cursor moves sent before this event
};

class FakeMouse : public MouseOutput {
public:
    void send(DWORD flags, int) override { events.push_back({flags, pos, moves}); }
    bool setPos(POINT pt) override {
        if (pt.x != pos.x || pt.y != pos.y) ++moves;
        pos = pt;
        return true;
    }
    bool getPos(POINT& pt) override {
        pt = pos;
        return true;
    }
    std::vector<Event> events;
    POINT pos{0, 0};
    int moves = 0;
};

constexpr float kDt = 1.0f / 90;
constexpr int kHand = 1;

long pixelAt(float yawDeg) {
    // Yaw turns forward (-Z) towards -X: left on the screen.
    return std::lround(1280 - std::tan(degToRad(yawDeg)) * 1.4f / 1.5f * 2560);
}

struct Rig {
    FakeMouse mouse;
    PointerInput pointer{&mouse};
    std::vector<ScreenTarget> screens;
    std::vector<PanelTarget> panels;

    Rig() {
        pointer.configure(0, 0);  // no laser tilt, no smoothing
        ScreenTarget s;
        s.pose.position = {0, 0, -1.4f};
        s.widthM = 1.5f;
        s.heightM = 1.5f * 1440 / 2560;
        s.rect = {0, 0, 2560, 1440, true};
        screens.push_back(s);
    }

    void frame(float yawDeg, float trigger) {
        pvrTrackingState tracking{};
        pvrPoseStatef& hand = tracking.HandPoses[kHand];
        hand.StatusFlags = pvrStatus_OrientationTracked | pvrStatus_PositionTracked;
        const Quat q = quatFromYaw(degToRad(yawDeg));
        hand.ThePose.Orientation = {q.x, q.y, q.z, q.w};
        pvrInputState input{};
        input.Trigger[kHand] = trigger;
        pointer.update(tracking, input, screens, panels, kDt, [](int) {});
    }
    // Holds still (or keeps the trigger) for a while.
    void hold(float yawDeg, float trigger, float seconds) {
        for (float t = 0; t < seconds; t += kDt) frame(yawDeg, trigger);
    }
    // Moves from one yaw to another over `seconds`, the trigger going from `fromTrigger` to `toTrigger`.
    void sweep(float fromYaw, float toYaw, float fromTrigger, float toTrigger, float seconds) {
        const int frames = std::max(1, static_cast<int>(std::lround(seconds / kDt)));
        for (int i = 1; i <= frames; ++i) {
            const float k = static_cast<float>(i) / frames;
            frame(fromYaw + (toYaw - fromYaw) * k, fromTrigger + (toTrigger - fromTrigger) * k);
        }
    }
    // Aims somewhere first, so the controller owns the cursor (as after any earlier use).
    void start(float yawDeg) {
        hold(yawDeg + 6, 0, 0.1f);
        hold(yawDeg, 0, 0.3f);
        mouse.events.clear();
        mouse.moves = 0;
    }
    const Event* find(DWORD flags, int nth = 0) const {
        for (const Event& e : mouse.events) {
            if (e.flags == flags && nth-- == 0) return &e;
        }
        return nullptr;
    }
};

bool within(long a, long b, long tolerance = 2) { return std::labs(a - b) <= tolerance; }

// Pulling the trigger turns the controller 2 degrees, letting go 1 more: still a click where it pointed before.
void tapWithJerkIsAClickWhereAimed() {
    Rig r;
    r.start(0);
    r.sweep(0, -2, 0, 1, 4 * kDt);
    r.hold(-2, 1, 3 * kDt);
    r.sweep(-2, -3, 1, 0, 3 * kDt);
    const Event* down = r.find(MOUSEEVENTF_LEFTDOWN);
    const Event* up = r.find(MOUSEEVENTF_LEFTUP);
    CHECK(down && up);
    if (!down || !up) return;
    CHECK(within(down->at.x, pixelAt(0)));
    CHECK(up->at.x == down->at.x && up->at.y == down->at.y);
}

// A slow, shaky press held for a second (under 1.5 degrees of wobble) stays a click.
void heldShakyPressStaysAClick() {
    Rig r;
    r.start(0);
    r.sweep(0, 0, 0, 1, 0.1f);
    for (int i = 0; i < 90; ++i) r.frame(i % 2 ? 1.0f : -1.0f, 1);
    r.sweep(0, 0, 1, 0, 0.1f);
    const Event* down = r.find(MOUSEEVENTF_LEFTDOWN);
    const Event* up = r.find(MOUSEEVENTF_LEFTUP);
    CHECK(down && up);
    if (!down || !up) return;
    CHECK(up->at.x == down->at.x);
}

// Press, hold still, then move 10 degrees: a drag from the press point to where it ended, before letting go jerked it.
void holdThenMoveDrags() {
    Rig r;
    r.start(0);
    r.sweep(0, 0, 0, 1, 0.05f);
    r.hold(0, 1, 0.4f);
    r.sweep(0, 10, 1, 1, 0.5f);
    r.hold(10, 1, 0.2f);
    r.sweep(10, 12, 1, 0, 3 * kDt);
    const Event* down = r.find(MOUSEEVENTF_LEFTDOWN);
    const Event* up = r.find(MOUSEEVENTF_LEFTUP);
    CHECK(down && up);
    if (!down || !up) return;
    CHECK(within(down->at.x, pixelAt(0)));
    CHECK(within(up->at.x, pixelAt(10), 3));
}

// A quick flick past 5 degrees right after pressing is a drag too.
void quickFlickDrags() {
    Rig r;
    r.start(0);
    r.sweep(0, 0, 0, 1, 0.05f);
    r.sweep(0, 15, 1, 1, 0.15f);
    r.hold(15, 1, 0.1f);
    r.sweep(15, 15, 1, 0, 0.05f);
    const Event* down = r.find(MOUSEEVENTF_LEFTDOWN);
    const Event* up = r.find(MOUSEEVENTF_LEFTUP);
    CHECK(down && up);
    if (!down || !up) return;
    CHECK(within(down->at.x, pixelAt(0)));
    CHECK(within(up->at.x, pixelAt(15), 3));
}

// Two taps 1 degree apart within the double-click time land on the same pixel.
void doubleClickLandsOnOneSpot() {
    Rig r;
    r.start(0);
    r.sweep(0, 0, 0, 1, 0.05f);
    r.sweep(0, 0, 1, 0, 0.05f);
    r.hold(1, 0, 0.1f);
    r.sweep(1, 1, 0, 1, 0.05f);
    r.sweep(1, 1, 1, 0, 0.05f);
    const Event* first = r.find(MOUSEEVENTF_LEFTDOWN, 0);
    const Event* second = r.find(MOUSEEVENTF_LEFTDOWN, 1);
    CHECK(first && second);
    if (!first || !second) return;
    CHECK(first->at.x == second->at.x && first->at.y == second->at.y);
}

// Two quick taps on things 4 degrees apart stay two separate clicks.
void quickTapsApartStayApart() {
    Rig r;
    r.start(0);
    r.sweep(0, 0, 0, 1, 0.05f);
    r.sweep(0, 0, 1, 0, 0.05f);
    r.sweep(0, 4, 0, 0, 0.1f);
    r.sweep(4, 4, 0, 1, 0.05f);
    r.sweep(4, 4, 1, 0, 0.05f);
    const Event* second = r.find(MOUSEEVENTF_LEFTDOWN, 1);
    CHECK(second && within(second->at.x, pixelAt(4)));
}

// A finger resting on the trigger while aiming: the press lands where the laser is when it's pulled, not where the
// finger first touched it.
void restingFingerClicksWhereItIs() {
    Rig r;
    r.start(0);
    r.sweep(0, 0, 0, 0.3f, 0.05f);
    r.sweep(0, 8, 0.3f, 0.3f, 1.0f);
    r.hold(8, 0.3f, 0.2f);
    r.sweep(8, 8, 0.3f, 1, 0.05f);
    r.sweep(8, 8, 1, 0, 0.05f);
    const Event* down = r.find(MOUSEEVENTF_LEFTDOWN);
    CHECK(down && within(down->at.x, pixelAt(8)));
}

// Between press and release of a click the cursor isn't moved at all (Windows would see a small drag).
void clickDoesntMoveCursorWhileDown() {
    Rig r;
    r.start(0);
    r.sweep(0, -1, 0, 1, 4 * kDt);
    r.hold(-1.2f, 1, 0.1f);
    r.frame(-0.8f, 1);
    r.sweep(-0.8f, -1.5f, 1, 0, 3 * kDt);
    const Event* down = r.find(MOUSEEVENTF_LEFTDOWN);
    const Event* up = r.find(MOUSEEVENTF_LEFTUP);
    CHECK(down && up && up->movesBefore == down->movesBefore);
}

}  // namespace

int main() {
    tapWithJerkIsAClickWhereAimed();
    heldShakyPressStaysAClick();
    holdThenMoveDrags();
    quickFlickDrags();
    doubleClickLandsOnOneSpot();
    quickTapsApartStayApart();
    restingFingerClicksWhereItIs();
    clickDoesntMoveCursorWhileDown();
    if (g_failures == 0) std::printf("input_test: all passed\n");
    return g_failures == 0 ? 0 : 1;
}
