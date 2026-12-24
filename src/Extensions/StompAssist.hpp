#pragma once

namespace GTS::Ext {

    enum class StompAssistAction {
        Normal,
        Strong,
        Trample,
    };

    struct StompAssistResult {
        bool handled = false;
        Actor* primaryTarget = nullptr;
    };

    // Standing-only takeover: when enabled and at least one eligible target is attached,
    // resets stomp AutoAim blends, attaches target(s) underfoot, triggers standing KillMove
    // for the player's primary target, and returns handled=true so callers skip vanilla AutoAim.
    // preferredTarget: when set, only that actor is assisted (used by AI stomp start).
    StompAssistResult TryStompAssistTakeover(
        Actor* a_giant,
        bool a_right,
        StompAssistAction a_action,
        Actor* a_preferredTarget = nullptr);

    void ResetStompAssist();
    bool IsStompAssistActive(Actor* a_actor);
    // Same formula as CollectTargets: radius * 1.6 * visual scale.
    float GetStompAssistSearchDistance(Actor* a_giant);
    float GetStompAssistSizeThreshold();

}
