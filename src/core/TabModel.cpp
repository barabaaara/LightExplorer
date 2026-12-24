// LightExplorerCore: 場所・履歴・タブ一覧（画面に依存しない）
#include "TabModel.h"
#include "StringUtil.h"

namespace le {

bool Location::SameAs(const Location& o) const {
    return IEquals(parsingName, o.parsingName) && searchKeyword == o.searchKeyword;
}

// ---- History ----
void History::PushLimited(std::vector<Location>& list, const Location& loc) {
    if (loc.Empty()) return;
    list.push_back(loc);
    if (list.size() > kMax) list.erase(list.begin(), list.begin() + static_cast<std::ptrdiff_t>(list.size() - kMax));
}

void History::RecordNavigate(const Location& from) {
    PushLimited(back_, from);
    forward_.clear();
}

void History::CommitBack(const Location& from) {
    if (back_.empty()) return;
    back_.pop_back();
    PushLimited(forward_, from);
}

void History::CommitForward(const Location& from) {
    if (forward_.empty()) return;
    forward_.pop_back();
    PushLimited(back_, from);
}

void History::Clear() {
    back_.clear();
    forward_.clear();
}

void History::Restore(const std::vector<Location>& back, const std::vector<Location>& forward) {
    Clear();
    for (const auto& l : back) PushLimited(back_, l);
    for (const auto& l : forward) PushLimited(forward_, l);
}

bool IsMove(NavKind kind) { return kind != NavKind::Load && kind != NavKind::Refresh; }

// ---- TabModel ----
TabData* TabModel::Find(uint32_t id) {
    for (auto& t : tabs_) {
        if (t.id == id) return &t;
    }
    return nullptr;
}

const TabData* TabModel::Find(uint32_t id) const {
    for (const auto& t : tabs_) {
        if (t.id == id) return &t;
    }
    return nullptr;
}

int TabModel::IndexOf(uint32_t id) const {
    for (size_t i = 0; i < tabs_.size(); ++i) {
        if (tabs_[i].id == id) return static_cast<int>(i);
    }
    return -1;
}

uint32_t TabModel::Add(const Location& loc, int index) {
    TabData t;
    const uint32_t id = nextId_++;
    t.id = id;
    t.location = loc;
    if (index < 0 || static_cast<size_t>(index) > tabs_.size()) index = static_cast<int>(tabs_.size());
    tabs_.insert(tabs_.begin() + index, std::move(t));
    if (activeId_ == 0) activeId_ = id;
    return id;
}

uint32_t TabModel::Duplicate(uint32_t id) {
    int idx = IndexOf(id);
    if (idx < 0) return 0;
    TabData t = tabs_[static_cast<size_t>(idx)];
    const uint32_t newId = nextId_++;
    t.id = newId;
    t.locked = false;
    tabs_.insert(tabs_.begin() + idx + 1, std::move(t));
    return newId;
}

TabModel::CloseResult TabModel::Close(uint32_t id) {
    int idx = IndexOf(id);
    if (idx < 0) return CloseResult::NotFound;
    if (tabs_.size() <= 1) return CloseResult::LastTab;
    if (tabs_[static_cast<size_t>(idx)].locked) return CloseResult::Locked;
    closed_.push_back(ClosedTab{std::move(tabs_[static_cast<size_t>(idx)]), static_cast<size_t>(idx)});
    if (closed_.size() > kMaxClosed) closed_.erase(closed_.begin());
    tabs_.erase(tabs_.begin() + idx);
    if (activeId_ == id) {
        size_t next = static_cast<size_t>(idx) < tabs_.size() ? static_cast<size_t>(idx) : tabs_.size() - 1;
        activeId_ = tabs_[next].id;
    }
    return CloseResult::Closed;
}

uint32_t TabModel::ReopenClosed() {
    if (closed_.empty()) return 0;
    ClosedTab c = std::move(closed_.back());
    closed_.pop_back();
    activeId_ = nextId_++;
    c.data.id = activeId_;
    size_t index = std::min(c.index, tabs_.size());
    tabs_.insert(tabs_.begin() + static_cast<std::ptrdiff_t>(index), std::move(c.data));
    return activeId_;
}

void TabModel::Move(uint32_t id, size_t insertBefore) {
    int from = IndexOf(id);
    if (from < 0) return;
    size_t f = static_cast<size_t>(from);
    if (insertBefore > tabs_.size()) insertBefore = tabs_.size();
    if (insertBefore == f || insertBefore == f + 1) return;  // 位置が変わらない
    auto at = [&](size_t i) { return tabs_.begin() + static_cast<std::ptrdiff_t>(i); };
    if (insertBefore > f) {
        std::rotate(at(f), at(f + 1), at(insertBefore));  // 右へ動かす：間のタブを 1 つずつ左へ詰める
    } else {
        std::rotate(at(insertBefore), at(f), at(f + 1));  // 左へ動かす：間のタブを 1 つずつ右へずらす
    }
}

void TabModel::SetLocked(uint32_t id, bool locked) {
    if (TabData* t = Find(id)) t->locked = locked;
}

bool TabModel::Select(uint32_t id) {
    if (!Find(id)) return false;
    activeId_ = id;
    return true;
}

uint32_t TabModel::TargetForNavigation(uint32_t id, NavKind kind) {
    TabData* t = Find(id);
    if (!t) return 0;
    if (!t->locked || !IsMove(kind)) return id;
    uint32_t dup = Duplicate(id);
    activeId_ = dup;
    return dup;
}

void TabModel::CommitNavigation(uint32_t id, NavKind kind, const Location& newLocation) {
    TabData* t = Find(id);
    if (!t) return;
    switch (kind) {
    case NavKind::Normal:
    case NavKind::Up:
    case NavKind::Search:
        if (!t->location.Empty() && !t->location.SameAs(newLocation)) t->history.RecordNavigate(t->location);
        break;
    case NavKind::Back:
        t->history.CommitBack(t->location);
        break;
    case NavKind::Forward:
        t->history.CommitForward(t->location);
        break;
    case NavKind::Load:
    case NavKind::Refresh:
        break;
    }
    t->location = newLocation;
}

void TabModel::UpdateTitle(uint32_t id, const std::wstring& title) {
    if (TabData* t = Find(id)) t->location.title = title;
}

}  // namespace le
