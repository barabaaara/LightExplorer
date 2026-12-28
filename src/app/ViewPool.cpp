// LightExplorer: 表示部品の保持と使い回し（最大 N 個）
#include "ViewPool.h"

ViewPool::ViewPool(HWND parent, IHostEvents* events) : parent_(parent), events_(events) {}

ViewPool::~ViewPool() { DestroyAll(); }

std::vector<le::PoolSlot> ViewPool::PolicyView() const {
    std::vector<le::PoolSlot> view;
    view.reserve(slots_.size());
    for (const auto& s : slots_) view.push_back(le::PoolSlot{s.tabId, s.lastUsed});
    return view;
}

ViewPool::AcquireResult ViewPool::Acquire(uint32_t tabId, uint32_t protectTabId, const RECT& rc) {
    AcquireResult result;
    le::PoolDecision d = le::DecideHost(PolicyView(), capacity_, tabId, protectTabId);
    if (d.kind == le::PoolDecision::Kind::UseExisting) {
        Slot& s = slots_[static_cast<size_t>(d.slot)];
        s.lastUsed = ++counter_;
        result.host = s.host;
        result.existing = true;
        return result;
    }
    if (d.kind == le::PoolDecision::Kind::Reuse) {
        Slot& s = slots_[static_cast<size_t>(d.slot)];
        result.previousTab = s.tabId;
        s.tabId = tabId;
        s.lastUsed = ++counter_;
        s.host->SetBounds(rc);
        result.host = s.host;
        return result;
    }
    auto* host = new ShellViewHost(events_, panes_);
    HRESULT hr = host->Create(parent_, rc);
    if (FAILED(hr)) {
        LE_LOG_ERROR(L"ViewPool", L"表示部品の作成に失敗 (hr=0x%08lX)", static_cast<unsigned long>(hr));
        host->Destroy();
        host->Release();
        return result;
    }
    slots_.push_back(Slot{host, tabId, ++counter_});
    result.host = host;
    return result;
}

ShellViewHost* ViewPool::HostOf(uint32_t tabId) const {
    if (tabId == 0) return nullptr;
    for (const auto& s : slots_) {
        if (s.tabId == tabId) return s.host;
    }
    return nullptr;
}

uint32_t ViewPool::TabOf(const ShellViewHost* host) const {
    for (const auto& s : slots_) {
        if (s.host == host) return s.tabId;
    }
    return 0;
}

void ViewPool::Touch(uint32_t tabId) {
    for (auto& s : slots_) {
        if (s.tabId == tabId) s.lastUsed = ++counter_;
    }
}

void ViewPool::Unbind(uint32_t tabId) {
    for (auto& s : slots_) {
        if (s.tabId == tabId) {
            s.tabId = 0;
            s.lastUsed = 0;
            s.host->SetVisible(false);
        }
    }
}

void ViewPool::Trim(uint32_t protectTabId) {
    std::vector<int> remove = le::SlotsToRelease(PolicyView(), capacity_, protectTabId);
    std::sort(remove.begin(), remove.end(), std::greater<int>());
    for (int i : remove) DestroySlot(static_cast<size_t>(i));
}

void ViewPool::SetBoundsAll(const RECT& rc, bool visibleOnly) {
    for (auto& s : slots_) {
        if (!visibleOnly || s.host->Shown()) s.host->SetBounds(rc);
    }
}

void ViewPool::HideAllExcept(const ShellViewHost* keep) {
    for (auto& s : slots_) {
        if (s.host != keep) s.host->SetVisible(false);
    }
}

void ViewPool::MarkAllStale() {
    for (auto& s : slots_) s.host->MarkStale();
}

void ViewPool::DestroySlot(size_t index) {
    ShellViewHost* host = slots_[index].host;
    slots_.erase(slots_.begin() + static_cast<std::ptrdiff_t>(index));
    host->Destroy();
    host->Release();
}

void ViewPool::DestroyAll() {
    while (!slots_.empty()) DestroySlot(slots_.size() - 1);
}
