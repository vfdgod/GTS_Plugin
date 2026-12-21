#pragma once

namespace GTS::Ext::ShrinkRecall {

    void RegisterEvents();
    void Reset();
    void Update();
    void RequestRecall(bool a_notifyEmpty, bool a_notifySuccess);
    bool HasPendingRecall();
    std::size_t RecallNow(bool a_notifyEmpty, bool a_notifySuccess);

}
