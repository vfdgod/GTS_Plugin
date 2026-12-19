#pragma once

namespace GTS::Ext::ShrinkRecall {

    void RegisterEvents();
    void Update();
    std::size_t RecallNow(bool a_notifyEmpty, bool a_notifySuccess);

}
