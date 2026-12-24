// LightExplorerCore: 表示部品（ファイル一覧）を、どのタブに割り当てるかの判定
#include "ViewPoolPolicy.h"

namespace le {

PoolDecision DecideHost(const std::vector<PoolSlot>& slots, size_t capacity, uint32_t requestTabId,
                        uint32_t protectTabId) {
    PoolDecision d;
    for (size_t i = 0; i < slots.size(); ++i) {
        if (slots[i].tabId == requestTabId && requestTabId != 0) {
            d.kind = PoolDecision::Kind::UseExisting;
            d.slot = static_cast<int>(i);
            return d;
        }
    }
    for (size_t i = 0; i < slots.size(); ++i) {
        if (slots[i].tabId == 0) {
            d.kind = PoolDecision::Kind::Reuse;
            d.slot = static_cast<int>(i);
            return d;
        }
    }
    if (slots.size() < std::max<size_t>(capacity, 1)) {
        d.kind = PoolDecision::Kind::CreateNew;
        return d;
    }
    int best = -1;
    for (size_t i = 0; i < slots.size(); ++i) {
        if (slots[i].tabId == protectTabId) continue;
        if (best < 0 || slots[i].lastUsed < slots[static_cast<size_t>(best)].lastUsed) best = static_cast<int>(i);
    }
    if (best < 0) best = 0;  // 上限 1 で、表示中のタブしかない場合はそれを使い回す
    d.kind = PoolDecision::Kind::Reuse;
    d.slot = best;
    return d;
}

std::vector<int> SlotsToRelease(const std::vector<PoolSlot>& slots, size_t capacity, uint32_t protectTabId) {
    std::vector<int> result;
    capacity = std::max<size_t>(capacity, 1);
    if (slots.size() <= capacity) return result;
    size_t excess = slots.size() - capacity;
    std::vector<int> order;
    for (size_t i = 0; i < slots.size(); ++i) {
        if (slots[i].tabId != protectTabId || protectTabId == 0) order.push_back(static_cast<int>(i));
    }
    std::sort(order.begin(), order.end(), [&](int a, int b) {
        bool fa = slots[static_cast<size_t>(a)].tabId == 0, fb = slots[static_cast<size_t>(b)].tabId == 0;
        if (fa != fb) return fa;  // 空きを先に
        return slots[static_cast<size_t>(a)].lastUsed < slots[static_cast<size_t>(b)].lastUsed;
    });
    for (size_t i = 0; i < order.size() && result.size() < excess; ++i) result.push_back(order[i]);
    return result;
}

}  // namespace le
