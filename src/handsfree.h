#pragma once

// Hands-free mode's one button: both of the headset's volume buttons held together.
//   While the overlay shows: press (under 1 s) = click where you look; hold 1..2 s and let go = hide the overlay;
//   hold 2 s = hold down (drag) until let go.
//   While it's hidden: a press shows it (and nothing else happens until both are let go).
// Pure logic, no Windows or PVR, so it can be unit tested; the overlay feeds it the buttons every frame.

namespace pd {

class HandsFreeButton {
public:
    static constexpr double kToggleSeconds = 1.0;  // held this long, letting go toggles the overlay
    static constexpr double kHoldSeconds = 2.0;    // held this long, it holds down (drag)
    static constexpr double kRingDelay = 0.2;      // a quick click shows nothing

    enum class Event { None, Show, Click, Toggle, HoldStart, HoldEnd };
    enum class Stage { Idle, Pressing, ToggleArmed, Holding, Consumed };

    // `bothDown`: both volume buttons are held. `visible`: the overlay is shown.
    Event update(bool bothDown, bool visible, double now);
    // Forget a press in progress (hands-free switched off); a hold in progress ends with HoldEnd.
    Event cancel();

    Stage stage() const { return m_stage; }
    bool pressed() const { return m_stage != Stage::Idle; }
    // The progress rings: the inner one fills over the first second, the outer one over the next two.
    bool showRings(double now) const;
    float innerProgress(double now) const;
    float outerProgress(double now) const;

private:
    Stage m_stage = Stage::Idle;
    double m_since = 0;
};

}  // namespace pd
