// LightExplorer: 表示部品の保持と使い回し（最大 N 個）
#pragma once
#include "ShellViewHost.h"

class ViewPool {
public:
    ViewPool(HWND parent, IHostEvents* events);
    ~ViewPool();
    ViewPool(const ViewPool&) = delete;
    ViewPool& operator=(const ViewPool&) = delete;

    void SetCapacity(size_t capacity) { capacity_ = std::max<size_t>(capacity, 1); }
    void SetPaneConfig(const PaneConfig& panes) { panes_ = panes; }

    struct AcquireResult {
        ShellViewHost* host = nullptr;
        bool existing = false;     // すでにこのタブに割り当て済みだった
        uint32_t previousTab = 0;  // 使い回した場合、元の割り当て先
    };
    // tabId に表示部品を割り当てる（表示中のタブ protectTabId の部品は、できる限り使い回さない）
    AcquireResult Acquire(uint32_t tabId, uint32_t protectTabId, const RECT& rc);
    ShellViewHost* HostOf(uint32_t tabId) const;
    uint32_t TabOf(const ShellViewHost* host) const;
    void Touch(uint32_t tabId);
    // タブを閉じたとき：表示部品を空きにする（破棄はせず、次に使い回す）
    void Unbind(uint32_t tabId);
    // 上限を超えた分を破棄する
    void Trim(uint32_t protectTabId);
    // visibleOnly：見えている表示部品だけ（保持しているタブが多いと、すべてを変えるのは時間がかかるため）
    void SetBoundsAll(const RECT& rc, bool visibleOnly = false);
    // keep 以外の表示部品を隠す
    void HideAllExcept(const ShellViewHost* keep);
    // すべての表示部品に、一覧の更新が必要な印を付ける（LST-05）
    void MarkAllStale();
    void DestroyAll();
    size_t Count() const { return slots_.size(); }

private:
    struct Slot {
        ShellViewHost* host;
        uint32_t tabId;
        uint64_t lastUsed;
    };
    void DestroySlot(size_t index);
    // 割り当ての判定（ViewPoolPolicy）に渡す一覧
    std::vector<le::PoolSlot> PolicyView() const;

    HWND parent_;
    IHostEvents* events_;
    PaneConfig panes_;
    size_t capacity_ = 10;
    uint64_t counter_ = 0;
    std::vector<Slot> slots_;
};
