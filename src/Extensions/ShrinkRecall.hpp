#pragma once

#include "Config/Settings/SettingsExtensions.hpp"

namespace GTS::Ext::ShrinkRecall {

    void RegisterEvents();
    void Reset();
    void Update();
    void RequestRecall(bool a_notifyEmpty, bool a_notifySuccess);
    bool HasPendingRecall();
    std::size_t RecallNow(bool a_notifyEmpty, bool a_notifySuccess);

    float GetSearchRadius();
    float GetPlayerDistance();
    float GetActorSpacing();
    LShrinkRecallPlacement_t GetPlacementMode();
    RE::NiPoint3 ComputePlacementOffset(
        std::size_t a_index,
        LShrinkRecallPlacement_t a_placement,
        const RE::NiPoint3& a_forward,
        const RE::NiPoint3& a_right
    );

}
