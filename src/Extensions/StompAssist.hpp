#pragma once

namespace GTS::Ext {

    enum class StompAssistAction {
        Normal,
        Strong,
        Trample,
    };

    // preferredTarget: when set, only that actor is assisted (used by AI stomp start).
    void TryStompAssist(Actor* a_giant, bool a_right, StompAssistAction a_action, Actor* a_preferredTarget = nullptr);
    void ResetStompAssist();
    bool IsStompAssistActive(Actor* a_actor);
    // Same formula as CollectTargets: radius * 1.6 * visual scale.
    float GetStompAssistSearchDistance(Actor* a_giant);
    float GetStompAssistSizeThreshold();

}
