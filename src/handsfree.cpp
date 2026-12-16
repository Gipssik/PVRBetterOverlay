#include "handsfree.h"

#include <algorithm>

namespace pd {

HandsFreeButton::Event HandsFreeButton::update(bool bothDown, bool visible, double now) {
    const double held = now - m_since;
    switch (m_stage) {
        case Stage::Idle:
            if (!bothDown) return Event::None;
            m_since = now;
            if (!visible) {
                m_stage = Stage::Consumed;
                return Event::Show;
            }
            m_stage = Stage::Pressing;
            return Event::None;
        case Stage::Pressing:
        case Stage::ToggleArmed:
            if (!visible) {  // hidden meanwhile (Home): this press is done
                m_stage = Stage::Consumed;
                return Event::None;
            }
            if (!bothDown) {
                const bool toggle = m_stage == Stage::ToggleArmed;
                m_stage = Stage::Idle;
                return toggle ? Event::Toggle : Event::Click;
            }
            if (held >= kHoldSeconds) {
                m_stage = Stage::Holding;
                return Event::HoldStart;
            }
            if (held >= kToggleSeconds) m_stage = Stage::ToggleArmed;
            return Event::None;
        case Stage::Holding:
            if (bothDown && visible) return Event::None;
            m_stage = bothDown ? Stage::Consumed : Stage::Idle;
            return Event::HoldEnd;
        case Stage::Consumed:
            if (!bothDown) m_stage = Stage::Idle;
            return Event::None;
    }
    return Event::None;
}

HandsFreeButton::Event HandsFreeButton::cancel() {
    const bool holding = m_stage == Stage::Holding;
    m_stage = Stage::Idle;
    return holding ? Event::HoldEnd : Event::None;
}

bool HandsFreeButton::showRings(double now) const {
    switch (m_stage) {
        case Stage::Pressing: return now - m_since >= kRingDelay;
        case Stage::ToggleArmed:
        case Stage::Holding: return true;
        default: return false;
    }
}

float HandsFreeButton::innerProgress(double now) const {
    if (m_stage == Stage::Idle || m_stage == Stage::Consumed) return 0;
    return static_cast<float>(std::clamp((now - m_since) / kToggleSeconds, 0.0, 1.0));
}

float HandsFreeButton::outerProgress(double now) const {
    if (m_stage == Stage::Idle || m_stage == Stage::Consumed) return 0;
    return static_cast<float>(std::clamp((now - m_since - kToggleSeconds) / (kHoldSeconds - kToggleSeconds), 0.0, 1.0));
}

}  // namespace pd
