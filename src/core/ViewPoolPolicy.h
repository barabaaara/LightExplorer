// LightExplorerCore: 表示部品（ファイル一覧）を、どのタブに割り当てるかの判定
#pragma once
#include "CoreCommon.h"

namespace le {

struct PoolSlot {
    uint32_t tabId = 0;        // 割り当て先のタブ（0 は空き）
    uint64_t lastUsed = 0;     // 最後に使った順番（大きいほど新しい）
};

struct PoolDecision {
    enum class Kind { UseExisting, CreateNew, Reuse } kind = Kind::CreateNew;
    int slot = -1;  // UseExisting・Reuse のときの対象
};

// requestTabId を表示するための表示部品を決める。
// 優先順：割り当て済み → 空き → 上限未満なら新規作成 → 最も前に使ったもの（protectTabId 以外）を使い回す
PoolDecision DecideHost(const std::vector<PoolSlot>& slots, size_t capacity, uint32_t requestTabId,
                        uint32_t protectTabId);

// 上限を超えた分として破棄する表示部品（空き → 最も前に使ったものの順。protectTabId は除く）
std::vector<int> SlotsToRelease(const std::vector<PoolSlot>& slots, size_t capacity, uint32_t protectTabId);

}  // namespace le
