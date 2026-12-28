// LightExplorer: タブ操作・移動・ロック・履歴の調停（TabModel と表示部品をつなぐ）
#include "TabController.h"
#include "Diagnostics.h"
#include "ShellLocation.h"

#include <winnetwk.h>  // WNetAddConnection3（ネットワークの資格情報の入力。NAV-11）
#ifdef _MSC_VER
#pragma comment(lib, "mpr.lib")
#endif

namespace {
const wchar_t kAppTitle[] = L"LightExplorer";
const UINT kLoadingNoticeDelayMs = 300;  // 読み込みがこれより長くかかったら「読み込んでいます…」を表示する

const wchar_t* KindName(le::NavKind k) {
    switch (k) {
    case le::NavKind::Normal: return L"navigate";
    case le::NavKind::Up: return L"up";
    case le::NavKind::Back: return L"back";
    case le::NavKind::Forward: return L"forward";
    case le::NavKind::Search: return L"search";
    case le::NavKind::Load: return L"load";
    case le::NavKind::Refresh: return L"refresh";
    }
    return L"?";
}

// M01／M02
std::wstring NoticeText(const le::Location& loc) {
    const std::wstring& name = loc.parsingName;
    if (IsNetworkLocation(name)) return L"ネットワーク上の場所に接続できません。\n" + name;
    return L"フォルダーが見つかりません。\n" + (IsFileSystemPath(name) ? name : loc.title);
}

// M15：ユーザー名とパスワードが必要なネットワーク上の場所を開けなかった（NAV-11）。notice はお知らせ表示（［再試行］付き）のとき
std::wstring CredentialText(const le::Location& loc, bool notice) {
    std::wstring text = L"ネットワーク上の場所を開くには、ユーザー名とパスワードが必要です。\n" + loc.parsingName;
    if (notice) text += L"\n［再試行］を押すと、もう一度入力できます。";
    return text;
}

// M03
std::wstring NotFoundText(const std::wstring& input) { return L"「" + input + L"」が見つかりません。入力内容を確認してください。"; }

// HRESULT をログ・メッセージに出すときの値（%08lX で書く）
unsigned long Hex(HRESULT hr) { return static_cast<unsigned long>(hr); }
}  // namespace

TabController::TabController(HWND owner, IControllerUi* ui, const le::Settings* settings)
    : owner_(owner), ui_(ui), settings_(settings), pool_(owner, this) {
    resolver_.Init(owner);
    checker_.Init(owner);
    ConfigurePool();
}

void TabController::ConfigurePool() {
    pool_.SetCapacity(static_cast<size_t>(settings_->viewCacheCount));
    PaneConfig panes;
    panes.navPane = settings_->sidePanelVisible;
    pool_.SetPaneConfig(panes);
}

// ---- 起動・保存 ----
void TabController::LoadSession(const le::SessionData& session, const std::wstring& startupPath) {
    for (const auto& t : session.tabs) {
        uint32_t id = model_.Add(t.location);
        if (t.locked) model_.SetLocked(id, true);
        // 保存しておいた戻る/進む履歴を戻す（RST-07。フォルダにはアクセスしない）
        if (!t.back.empty() || !t.forward.empty()) {
            if (le::TabData* d = model_.Find(id)) d->history.Restore(t.back, t.forward);
        }
    }
    if (model_.Count() == 0) model_.Add(PcLocation());
    int active = session.activeIndex;
    if (active < 0 || static_cast<size_t>(active) >= model_.Count()) active = 0;
    model_.Select(model_.At(static_cast<size_t>(active)).id);
    std::wstring path = le::NormalizeAddressInput(startupPath);
    if (!path.empty()) {
        uint32_t id = model_.Add(LocationFromPath(path));
        model_.Select(id);
    }
}

le::SessionData TabController::Snapshot(bool withHistory) const {
    le::SessionData s;
    s.tabs.reserve(model_.Count());
    for (size_t i = 0; i < model_.Count(); ++i) {
        const le::TabData& t = model_.At(i);
        le::TabSnapshot ts;
        ts.location = WithoutSearch(t.location);  // 検索結果のタブは、検索したフォルダとして保存する
        ts.locked = t.locked;
        if (withHistory) {
            ts.back = t.history.BackList();
            ts.forward = t.history.ForwardList();
        }
        s.tabs.push_back(std::move(ts));
    }
    s.activeIndex = std::max(0, model_.ActiveIndex());
    return s;
}

// ---- 状態 ----
bool TabController::CanBack() const {
    const le::TabData* t = model_.Active();
    return t && t->history.CanBack();
}

bool TabController::CanForward() const {
    const le::TabData* t = model_.Active();
    return t && t->history.CanForward();
}

bool TabController::CanUp() const {
    const le::TabData* t = model_.Active();
    if (!t) return false;
    if (t->location.IsSearch()) return true;
    ShellViewHost* h = pool_.HostOf(t->id);
    auto it = runtime_.find(t->id);
    if (h && it != runtime_.end() && it->second.loaded) {
        PidlPtr cur = h->CurrentFolder();
        return cur && !ILIsEmpty(cur.get());
    }
    return true;
}

ShellViewHost* TabController::ActiveHost() {
    uint32_t id = model_.ActiveId();
    ShellViewHost* h = pool_.HostOf(id);
    return (h && Rt(id).loaded && h == displayed_) ? h : nullptr;
}

PidlPtr TabController::ActiveFolderPidl() {
    ShellViewHost* h = ActiveHost();
    return h ? h->CurrentFolder() : PidlPtr();
}

uint32_t TabController::DisplayedTabId() const { return displayed_ ? pool_.TabOf(displayed_) : 0; }

le::Location TabController::NewTabLocation() const {
    switch (settings_->newTabFolder) {
    case le::NewTabFolder::PC:
        return PcLocation();
    case le::NewTabFolder::Custom:
        if (!settings_->newTabCustomPath.empty()) return LocationFromPath(settings_->newTabCustomPath);
        break;
    case le::NewTabFolder::Current:
        break;
    }
    const le::TabData* t = model_.Active();
    if (!t || t->location.Empty()) return PcLocation();
    return WithoutSearch(t->location);
}

// ---- 表示 ----
void TabController::DisplayHost(ShellViewHost* host) {
    host->SetBounds(ui_->ViewRect());
    host->SetVisible(true);
    host->BringToTop();
    pool_.HideAllExcept(host);
    displayed_ = host;
}

void TabController::DisplayNone() {
    pool_.HideAllExcept(nullptr);
    displayed_ = nullptr;
}

void TabController::ShowConnecting(const std::wstring& parsingName) {
    DisplayNone();
    ui_->ShowNotice(L"接続しています…\n" + parsingName, false);
}

void TabController::ShowActive() {
    const le::TabData* t = model_.Active();
    if (!t) return;
    uint32_t id = t->id;
    le::Location loc = t->location;
    Runtime& rt = Rt(id);
    switchStart_ = NowMs();
    switchTab_ = id;
    KillTimer(owner_, kTimerLoading);
    ShellViewHost* host = pool_.HostOf(id);
    if (host && rt.loaded && !rt.pending.active) {
        pool_.Touch(id);
        DisplayHost(host);
        ui_->HideNotice();
        PerfLog::Instance().Write(L"switch-cached", loc.title, NowMs() - switchStart_, -1);
        switchStart_ = 0;
        ui_->OnActiveViewChanged();
        RefreshIfStale();
        return;
    }
    if (!rt.notice.empty() && !rt.pending.active) {
        DisplayNone();
        ui_->ShowNotice(rt.notice, true);
        ui_->OnActiveViewChanged();
        return;
    }
    if (!rt.pending.active) {
        BeginNav(id, loc, le::NavKind::Load);
    } else if (rt.pending.resolveId != 0) {
        ShowConnecting(rt.pending.target.parsingName);
    } else {
        SetTimer(owner_, kTimerLoading, kLoadingNoticeDelayMs, nullptr);
    }
    ui_->OnActiveViewChanged();
}

void TabController::AfterSelectionChanged() {
    ui_->OnTabsChanged();
    ShowActive();
    ui_->OnSessionDirty();
}

// ---- タブの操作 ----
void TabController::Activate(uint32_t id) {
    if (id == model_.ActiveId() || !model_.Select(id)) return;
    AfterSelectionChanged();
}

void TabController::ActivateIndex(int index) {
    if (index < 0 || static_cast<size_t>(index) >= model_.Count()) return;
    Activate(model_.At(static_cast<size_t>(index)).id);
}

void TabController::ActivateRelative(int delta) {
    int n = static_cast<int>(model_.Count());
    if (n <= 1) return;
    int idx = ((model_.ActiveIndex() + delta) % n + n) % n;
    ActivateIndex(idx);
}

void TabController::NewTab() {
    AddAndSelect(NewTabLocation());
}

void TabController::AddAndSelect(const le::Location& loc) {
    model_.Select(model_.Add(loc));
    AfterSelectionChanged();
}

void TabController::OpenInNewTab(const std::wstring& path) {
    std::wstring s = le::NormalizeAddressInput(path);
    if (!s.empty()) AddAndSelect(LocationFromPath(s));
}

void TabController::CloseTab(uint32_t id) {
    bool wasActive = id == model_.ActiveId();
    le::TabModel::CloseResult r = model_.Close(id);
    if (r == le::TabModel::CloseResult::LastTab || r == le::TabModel::CloseResult::Locked) {
        MessageBeep(MB_OK);
        return;
    }
    if (r != le::TabModel::CloseResult::Closed) return;
    ReleaseClosedTab(id);
    ui_->OnTabsChanged();
    if (wasActive) ShowActive();
    ui_->OnSessionDirty();
}

void TabController::ReleaseClosedTab(uint32_t id) {
    if (pool_.HostOf(id) == displayed_) displayed_ = nullptr;
    pool_.Unbind(id);
    runtime_.erase(id);
}

void TabController::CloseActive() { CloseTab(model_.ActiveId()); }

void TabController::CloseOthers(uint32_t keepId) {
    if (!model_.Find(keepId)) return;
    // 残すタブを先に選択する（閉じるたびに表示を切り替えないため）
    Activate(keepId);
    std::vector<uint32_t> ids;
    for (size_t i = 0; i < model_.Count(); ++i) {
        const le::TabData& t = model_.At(i);
        if (t.id != keepId && !t.locked) ids.push_back(t.id);
    }
    // 右端のタブから順に閉じる（閉じたタブ一覧に入る。開き直せるのは最後に閉じた 10 個まで）
    for (auto it = ids.rbegin(); it != ids.rend(); ++it) {
        if (model_.Close(*it) == le::TabModel::CloseResult::Closed) ReleaseClosedTab(*it);
    }
    LE_LOG_INFO(L"Tab", L"他のタブを閉じました（%u 個）", static_cast<unsigned>(ids.size()));
    ui_->OnTabsChanged();
    ui_->OnSessionDirty();
}

void TabController::ReopenClosed() {
    if (model_.ReopenClosed() == 0) {
        MessageBeep(MB_OK);
        return;
    }
    AfterSelectionChanged();
}

void TabController::Duplicate(uint32_t id) {
    uint32_t newId = model_.Duplicate(id);
    if (!newId) return;
    model_.Select(newId);
    AfterSelectionChanged();
}

void TabController::ToggleLock(uint32_t id) {
    const le::TabData* t = model_.Find(id);
    if (!t) return;
    model_.SetLocked(id, !t->locked);
    ui_->OnTabsChanged();
    ui_->OnSessionDirty();
}

void TabController::MoveTab(uint32_t id, size_t insertBefore) {
    model_.Move(id, insertBefore);
    ui_->OnTabsChanged();
    ui_->OnSessionDirty();
}

// ---- 移動 ----
void TabController::Navigate(const le::Location& target, le::NavKind kind, PidlPtr preParsed, bool fromAddress) {
    uint32_t id = model_.ActiveId();
    if (!id) return;
    // ロック中のタブなら、履歴ごと複製したタブが移動先になる
    uint32_t dest = model_.TargetForNavigation(id, kind);
    if (dest != id) {
        ui_->OnTabsChanged();
        switchStart_ = NowMs();
        switchTab_ = dest;
    }
    BeginNav(dest, target, kind, std::move(preParsed), fromAddress);
    ui_->OnSessionDirty();
}

void TabController::NavigateTo(const le::Location& target) { Navigate(target, le::NavKind::Normal); }

bool TabController::SubmitAddress(const std::wstring& text) {
    std::wstring s = le::NormalizeAddressInput(text);
    if (s.empty()) return true;
    if (IsNetworkLocation(s)) {
        Navigate(LocationFromPath(s), le::NavKind::Normal, PidlPtr(), true);
        return true;
    }
    HRESULT hr = S_OK;
    PidlPtr pidl = ParseLocation(s, &hr);
    if (!pidl) {
        LE_LOG_WARN(L"Address", L"入力を解析できません: %ls (hr=0x%08lX)", s.c_str(), Hex(hr));
        Warn(NotFoundText(le::Trim(text)));  // M03
        return false;
    }
    if (GetItemKind(pidl.get()) == ItemKind::File) {
        HRESULT ohr = OpenItem(owner_, pidl.get());
        if (FAILED(ohr)) LE_LOG_WARN(L"Address", L"ファイルを開けません: %ls (hr=0x%08lX)", s.c_str(), Hex(ohr));
        return true;
    }
    le::Location loc = LocationFromPidl(pidl.get());
    Navigate(loc, le::NavKind::Normal, std::move(pidl), false);
    return true;
}

void TabController::Back() {
    const le::TabData* t = model_.Active();
    if (!t || !t->history.CanBack()) return;
    le::Location target = t->history.BackTarget();
    Navigate(target, le::NavKind::Back);
}

void TabController::Forward() {
    const le::TabData* t = model_.Active();
    if (!t || !t->history.CanForward()) return;
    le::Location target = t->history.ForwardTarget();
    Navigate(target, le::NavKind::Forward);
}

void TabController::Up() {
    const le::TabData* t = model_.Active();
    if (!t) return;
    if (t->location.IsSearch()) {
        Navigate(WithoutSearch(t->location), le::NavKind::Up);
        return;
    }
    PidlPtr cur;
    if (ShellViewHost* h = pool_.HostOf(t->id)) {
        if (Rt(t->id).loaded) cur = h->CurrentFolder();
    }
    if (!cur) cur = ParseLocation(t->location.parsingName);
    if (!cur || ILIsEmpty(cur.get())) return;
    PidlPtr parent = ParentOf(cur.get());
    if (!parent) return;
    le::Location loc = LocationFromPidl(parent.get());
    Navigate(loc, le::NavKind::Up, std::move(parent));
}

void TabController::Refresh() {
    if (ShellViewHost* h = ActiveHost()) {
        h->Refresh();
    } else {
        Retry();
    }
}

void TabController::Search(const std::wstring& keyword) {
    std::wstring kw = le::Trim(keyword);
    const le::TabData* t = model_.Active();
    if (kw.empty() || !t) return;
    le::Location target = t->location;
    target.searchKeyword = kw;
    target.title = L"「" + kw + L"」の検索結果";
    Navigate(target, le::NavKind::Search);
}

void TabController::Retry() {
    const le::TabData* t = model_.Active();
    if (!t) return;
    Runtime& rt = Rt(t->id);
    rt.notice.clear();
    if (!rt.pending.active) BeginNav(t->id, t->location, le::NavKind::Load);
}

void TabController::BeginNav(uint32_t tabId, const le::Location& target, le::NavKind kind, PidlPtr preParsed,
                             bool fromAddress, bool autoRetry) {
    Runtime& rt = Rt(tabId);
    rt.pending = Pending();
    rt.pending.active = true;
    rt.pending.target = target;
    rt.pending.kind = kind;
    rt.pending.fromAddress = fromAddress;
    rt.pending.serial = nextNavSerial_++;
    rt.pending.noPrompt = autoRetry;
    rt.pending.startMs = NowMs();
    rt.lastStartMs = rt.pending.startMs;
    rt.notice.clear();
    if (preParsed) {
        ContinueNav(tabId, std::move(preParsed), S_OK);
        return;
    }
    if (IsNetworkLocation(target.parsingName)) {
        // ネットワーク上の場所は、ワーカースレッドで解析と到達確認をしてから移動する（PERF-06）
        rt.pending.resolveId = resolver_.Start(target.parsingName);
        if (model_.ActiveId() == tabId && (kind == le::NavKind::Load || !displayed_)) ShowConnecting(target.parsingName);
        return;
    }
    HRESULT hr = S_OK;
    PidlPtr pidl = ParseLocation(target.parsingName, &hr);
    ContinueNav(tabId, std::move(pidl), hr);
}

void TabController::ContinueNav(uint32_t tabId, PidlPtr pidl, HRESULT hr) {
    if (shuttingDown_ || !model_.Find(tabId)) return;
    Runtime& rt = Rt(tabId);
    if (!rt.pending.active) return;
    if (!pidl) {
        FailNav(tabId, FAILED(hr) ? hr : E_FAIL);
        return;
    }
    if (rt.pending.fromAddress && GetItemKind(pidl.get()) == ItemKind::File) {
        rt.pending = Pending();
        OpenItem(owner_, pidl.get());
        return;
    }
    if (rt.pending.target.IsSearch()) {
        PidlPtr search;
        HRESULT shr = CreateSearchFolder(pidl.get(), rt.pending.target.searchKeyword, rt.pending.target.title, &search);
        if (FAILED(shr) || !search) {
            rt.pending = Pending();
            LE_LOG_ERROR(L"Search", L"検索結果フォルダを作れません (hr=0x%08lX)", Hex(shr));
            Warn(le::Fmt(L"検索を実行できませんでした。（エラー：0x%08lX）", Hex(shr)));  // M04
            return;
        }
        pidl = std::move(search);
    }
    if (model_.ActiveId() != tabId) {
        // 選択されていないタブ：場所だけ更新し、次に選ばれたときに読み込む
        if (le::IsMove(rt.pending.kind)) CommitNav(tabId, rt.pending.kind, rt.pending.target);
        rt.pending = Pending();
        rt.loaded = false;
        rt.conn.Reset(NowMs());  // 場所が変わったため、接続の状態はまだ分からない（次の確認で決まる）
        ui_->OnTabsChanged();
        ui_->OnSessionDirty();
        return;
    }
    ShellViewHost* host = pool_.HostOf(tabId);
    if (!host) {
        ViewPool::AcquireResult ar = pool_.Acquire(tabId, DisplayedTabId(), ui_->ViewRect());
        if (!ar.host) {
            FailNav(tabId, E_FAIL);
            return;
        }
        if (ar.previousTab) {
            Runtime& prev = Rt(ar.previousTab);
            prev.loaded = false;
            prev.pending = Pending();
        }
        host = ar.host;
        if (host != displayed_) {
            // 読み込みが終わるまでは、今の表示の下に置いておく（前の内容が一瞬見えるのを防ぐ）
            host->SendToBottom();
            host->SetVisible(true);
            SetTimer(owner_, kTimerLoading, kLoadingNoticeDelayMs, nullptr);
        }
    }
    rt.pending.host = host;
    HRESULT nhr = host->Navigate(pidl.get());
    if (FAILED(nhr)) {
        Runtime& r2 = Rt(tabId);
        if (r2.pending.active && r2.pending.host == host) FailNav(tabId, nhr);
    }
}

void TabController::FailNav(uint32_t tabId, HRESULT hr) {
    Runtime& rt = Rt(tabId);
    Pending p = rt.pending;
    rt.pending = Pending();
    LE_LOG_WARN(L"Navigate", L"表示できません: %ls (hr=0x%08lX)", p.target.parsingName.c_str(), Hex(hr));
    // ユーザー名とパスワードが必要な共有フォルダ（資格情報の入力を取り消した場合など）は M15 で知らせる（NAV-11）
    bool credential = le::IsCredentialFailure(p.target.parsingName, hr);
    if (p.fromAddress) {
        Warn(credential ? CredentialText(p.target, false) : NotFoundText(p.target.parsingName));  // M15／M03
        return;
    }
    std::wstring text = credential ? CredentialText(p.target, p.kind == le::NavKind::Load) : NoticeText(p.target);
    if (p.kind == le::NavKind::Load) {
        rt.loaded = false;
        rt.notice = text;
        if (rt.conn.SetByNavigation(true, NowMs())) ui_->OnTabsChanged();  // タブのフォルダを表示できない：×印（TAB-12）
        if (model_.ActiveId() == tabId) {
            KillTimer(owner_, kTimerLoading);
            DisplayNone();
            ui_->ShowNotice(text, true);
            ui_->OnActiveViewChanged();
        }
    } else {
        Warn(text);
    }
}

void TabController::Warn(const std::wstring& text) const { MessageBoxW(owner_, text.c_str(), kAppTitle, MB_ICONWARNING); }

void TabController::OnResolved(std::unique_ptr<ResolveResult> result) {
    if (!result) return;
    bool found = false;
    uint32_t tabId = 0;
    for (auto& kv : runtime_) {
        if (kv.second.pending.active && kv.second.pending.resolveId == result->requestId) {
            tabId = kv.first;
            kv.second.pending.resolveId = 0;
            found = true;
            break;
        }
    }
    // 古い要求の結果は使わない（result の解放で PIDL も解放される）
    if (!found) return;
    if (FAILED(result->hr) || !result->pidl) {
        HRESULT hr = FAILED(result->hr) ? result->hr : E_FAIL;
        // ユーザー名とパスワードが必要な共有フォルダなら、Windows の資格情報の入力画面を出す（NAV-11）
        if (PromptCredentials(tabId, hr)) return;
        FailNav(tabId, hr);
    } else {
        ContinueNav(tabId, std::move(result->pidl), S_OK);
    }
}

bool TabController::PromptCredentials(uint32_t tabId, HRESULT hr) {
    if (shuttingDown_ || model_.ActiveId() != tabId || !model_.Find(tabId)) return false;  // 選択中のタブだけ
    Runtime& rt = Rt(tabId);
    if (!rt.pending.active || rt.pending.noPrompt || rt.pending.credentialTried) return false;
    std::wstring path = rt.pending.target.parsingName;
    if (!le::IsCredentialFailure(path, hr)) return false;
    std::wstring root = le::UncShareRoot(path);
    rt.pending.credentialTried = true;
    uint64_t serial = rt.pending.serial;
    LE_LOG_INFO(L"Credential", L"ユーザー名とパスワードの入力を求めます: %ls (hr=0x%08lX)", root.c_str(), Hex(hr));
    // Windows の「ネットワーク資格情報の入力」画面（メイン ウィンドウを持ち主にした、閉じるまで操作できない画面）。
    // ユーザー名とパスワードは Windows がやり取りし、本アプリには渡らない
    NETRESOURCEW nr{};
    nr.dwType = RESOURCETYPE_DISK;
    nr.lpRemoteName = &root[0];
    DWORD err = WNetAddConnection3W(owner_, &nr, nullptr, nullptr, CONNECT_INTERACTIVE | CONNECT_PROMPT);
    // 入力画面の間に、終了が始まった・タブが閉じられた・別の移動が始まった場合は何もしない
    if (shuttingDown_ || !model_.Find(tabId)) return true;
    Runtime& rt2 = Rt(tabId);
    if (!rt2.pending.active || rt2.pending.serial != serial) return true;
    if (err == NO_ERROR) {
        // 接続できた：もう一度到達を確かめてから移動する（もう一度失敗しても、入力画面は出さない）
        LE_LOG_INFO(L"Credential", L"接続しました: %ls", root.c_str());
        rt2.pending.resolveId = resolver_.Start(path);
        if (model_.ActiveId() == tabId && (rt2.pending.kind == le::NavKind::Load || !displayed_)) ShowConnecting(path);
        return true;
    }
    if (err == ERROR_CANCELLED) {
        LE_LOG_INFO(L"Credential", L"入力が取り消されました: %ls", root.c_str());
    } else {
        LE_LOG_WARN(L"Credential", L"接続できません: %ls (エラー %lu)", root.c_str(), err);
    }
    FailNav(tabId, hr);  // 元のエラー（資格情報のエラー）で知らせる（M15）
    return true;
}

void TabController::CommitNav(uint32_t tabId, le::NavKind kind, const le::Location& loc) {
    model_.CommitNavigation(tabId, kind, loc);
    // アドレスバーの履歴（NAV-09。設計書 4.17）：通常の移動・上へ・戻る・進むの移動先（検索結果は入れない）
    if (history_ && le::AddressHistory::Records(kind)) history_->Add(loc);
}

// ---- 接続できないタブの表示（TAB-12。設計書 4.16）----
void TabController::CheckConnections() {
    if (shuttingDown_) return;
    // サーバー（ドライブ）ごとに、確かめるフォルダをまとめる（同じフォルダは 1 回だけ）
    std::map<std::wstring, std::vector<std::wstring>> groups;
    for (size_t i = 0; i < model_.Count(); ++i) {
        const le::TabData& t = model_.At(i);
        const std::wstring& path = t.location.parsingName;
        if (path.empty() || !IsNetworkLocation(path)) continue;
        auto it = runtime_.find(t.id);
        if (it != runtime_.end() && it->second.pending.active) continue;  // 移動中のタブは、移動の結果で決まる
        std::wstring key = le::ConnectionHostKey(path);
        if (key.empty() || checking_.count(key)) continue;  // 前回の確認が終わっていないサーバーは飛ばす
        std::vector<std::wstring>& list = groups[key];
        bool known = false;
        for (const auto& p : list) {
            if (le::IEquals(p, path)) {
                known = true;
                break;
            }
        }
        if (!known) list.push_back(path);
    }
    double now = NowMs();
    for (auto& g : groups) {
        if (checker_.Start(g.first, std::move(g.second), now)) checking_.insert(g.first);
    }
}

void TabController::OnConnectionResult(std::unique_ptr<ConnectionCheckResult> result) {
    if (!result) return;
    checking_.erase(result->hostKey);
    if (shuttingDown_) return;
    bool changed = false;
    std::vector<uint32_t> retry;
    for (const auto& item : result->items) {
        bool reachable = SUCCEEDED(item.second);
        bool logged = false;
        for (size_t i = 0; i < model_.Count(); ++i) {
            const le::TabData& t = model_.At(i);
            if (!le::IEquals(t.location.parsingName, item.first)) continue;
            Runtime& rt = Rt(t.id);
            // 移動中のタブと、確認を始めた後に状態が決まったタブ（移動の結果など）には使わない
            if (rt.pending.active || rt.conn.IsStale(result->startedMs)) continue;
            if (reachable && !rt.notice.empty()) {
                if (model_.ActiveId() == t.id) {
                    // 表示できなかった選択中のタブ：接続できるようになったら、1 回だけ自動で読み込み直す（×印は読み込みの結果で決まる）
                    if (rt.conn.TakeAutoRetry()) retry.push_back(t.id);
                    continue;
                }
                rt.notice.clear();  // 選択中でないタブは、次に選んだときに読み込む
            }
            le::ConnectionChange c = rt.conn.ApplyCheck(reachable, result->startedMs);
            if (c == le::ConnectionChange::None) continue;
            changed = true;
            if (logged) continue;
            logged = true;
            if (c == le::ConnectionChange::BecameOffline) {
                LE_LOG_WARN(L"Connection", L"接続できません: %ls (hr=0x%08lX)", item.first.c_str(), Hex(item.second));
            } else {
                LE_LOG_INFO(L"Connection", L"接続できるようになりました: %ls", item.first.c_str());
            }
        }
    }
    if (changed) ui_->OnTabsChanged();
    RefreshIfStale();  // 接続できない間は後回しにしていた更新
    for (uint32_t id : retry) {
        const le::TabData* t = model_.Find(id);
        if (!t || model_.ActiveId() != id) continue;
        Runtime& rt = Rt(id);
        if (rt.pending.active) continue;
        LE_LOG_INFO(L"Connection", L"接続できるようになったため、読み込み直します: %ls", t->location.parsingName.c_str());
        rt.notice.clear();
        BeginNav(id, t->location, le::NavKind::Load, PidlPtr(), false, true);  // 資格情報の入力画面は出さない
    }
}

bool TabController::IsOffline(uint32_t id) const {
    auto it = runtime_.find(id);
    return it != runtime_.end() && it->second.conn.Offline();
}

void TabController::OnLockedNavigation(uint32_t tabId, PidlPtr pidl) {
    if (!pidl || !model_.Find(tabId)) return;
    le::Location loc = LocationFromPidl(pidl.get());
    if (model_.ActiveId() != tabId) model_.Select(tabId);
    uint32_t dest = model_.TargetForNavigation(tabId, le::NavKind::Normal);
    switchStart_ = NowMs();
    switchTab_ = dest;
    ui_->OnTabsChanged();
    BeginNav(dest, loc, le::NavKind::Normal, std::move(pidl));
    ui_->OnActiveViewChanged();
    ui_->OnSessionDirty();
}

void TabController::OnLoadingTimer() {
    KillTimer(owner_, kTimerLoading);
    uint32_t id = model_.ActiveId();
    Runtime& rt = Rt(id);
    if (rt.pending.active && rt.pending.host && rt.pending.host != displayed_) {
        DisplayNone();
        rt.pending.host->SetBounds(ui_->ViewRect());  // 枠のドラッグ中は、隠れている表示部品の大きさを後回しにしているため
        rt.pending.host->SetVisible(true);
        rt.pending.host->SendToBottom();
        ui_->ShowNotice(L"読み込んでいます…", false);
    }
}

void TabController::ApplySettings() {
    ConfigurePool();
    pool_.Trim(DisplayedTabId());
    for (auto& kv : runtime_) {
        if (!pool_.HostOf(kv.first)) kv.second.loaded = false;
    }
}

// ---- Windows のエクスプローラーの設定の反映（LST-05。設計書 4.22）----
void TabController::OnExplorerSettingsChanged() {
    if (shuttingDown_) return;
    pool_.MarkAllStale();
    RefreshIfStale();
}

void TabController::RefreshIfStale() {
    if (shuttingDown_) return;
    ShellViewHost* h = ActiveHost();
    if (!h || !h->Stale()) return;
    const Runtime& rt = Rt(model_.ActiveId());
    // 移動中なら、移動先の一覧は今の設定で表示される。接続できないフォルダは、待たされるため更新しない（印は残す）
    if (rt.pending.active || rt.conn.Offline()) return;
    h->Refresh();
}

void TabController::RecreateViews() {
    KillTimer(owner_, kTimerLoading);
    displayed_ = nullptr;
    pool_.DestroyAll();
    for (auto& kv : runtime_) {
        kv.second.loaded = false;
        kv.second.pending = Pending();
    }
    ShowActive();
}

void TabController::OnResize(bool visibleOnly) { pool_.SetBoundsAll(ui_->ViewRect(), visibleOnly); }

void TabController::Shutdown() {
    shuttingDown_ = true;
    KillTimer(owner_, kTimerLoading);
    displayed_ = nullptr;
    pool_.DestroyAll();
}

// ---- 表示部品からの通知 ----
bool TabController::PostLockedNavigation(uint32_t tabId, PCIDLIST_ABSOLUTE pidl) const {
    PidlPtr copy = ClonePidl(pidl);
    if (!PostMessageW(owner_, WM_APP_LOCKED_NAV, tabId, reinterpret_cast<LPARAM>(copy.get()))) return false;
    copy.release();  // 受け取った側（OnLockedNavigation）が解放する
    return true;
}

bool TabController::OnHostNavigationPending(ShellViewHost* host, PCIDLIST_ABSOLUTE pidl, bool ours) {
    if (shuttingDown_ || ours) return true;
    uint32_t tabId = pool_.TabOf(host);
    const le::TabData* t = model_.Find(tabId);
    if (t && t->locked && pidl) {
        // ロック中のタブ：移動を取り消し、移動先は複製したタブで開く（TAB-06）
        if (PostLockedNavigation(tabId, pidl)) Rt(tabId).redirectPosted = true;
        return false;
    }
    if (t) {
        // ファイル一覧の中での移動（ダブルクリックなど）の所要時間を測る（性能テスト用）
        Runtime& rt = Rt(tabId);
        rt.viewNavStartMs = NowMs();
        rt.lastStartMs = rt.viewNavStartMs;
    }
    return true;
}

void TabController::OnHostNavigationComplete(ShellViewHost* host, PCIDLIST_ABSOLUTE pidl, bool ours) {
    if (shuttingDown_) return;
    uint32_t tabId = pool_.TabOf(host);
    const le::TabData* t = model_.Find(tabId);
    if (!t) return;
    Runtime& rt = Rt(tabId);
    if (ours && rt.pending.active && rt.pending.host == host) {
        le::Location loc = rt.pending.target.IsSearch() ? rt.pending.target : LocationFromPidl(pidl);
        le::NavKind kind = rt.pending.kind;
        double ms = NowMs() - rt.pending.startMs;
        CommitNav(tabId, kind, loc);
        rt.pending = Pending();
        PerfLog::Instance().Write(KindName(kind), loc.title, ms, -1);
    } else if (!ours) {
        if (t->locked) {
            // 取り消しが効かなかった場合の代わりの処理（設計書 13 章 V-01）：
            // 移動先は複製したタブで開き（要求済みなら出し直さない）、このタブは元の場所に戻す
            if (!rt.redirectPosted) PostLockedNavigation(tabId, pidl);
            rt.redirectPosted = false;
            LE_LOG_WARN(L"Lock", L"ロック中のタブの移動を取り消せなかったため、元の場所に戻します");
            le::Location back = t->location;
            BeginNav(tabId, back, le::NavKind::Load);
            return;
        }
        rt.redirectPosted = false;
        // ファイル一覧やナビゲーション ウィンドウの中での移動は「通常の移動」
        le::Location loc = LocationFromPidl(pidl);
        CommitNav(tabId, le::NavKind::Normal, loc);
        if (rt.viewNavStartMs > 0) {
            PerfLog::Instance().Write(L"navigate-view", loc.title, NowMs() - rt.viewNavStartMs, -1);
            rt.viewNavStartMs = 0;
        }
    }
    rt.loaded = true;
    rt.notice.clear();
    rt.conn.SetByNavigation(false, NowMs());  // 表示できた：×印を消す（タブバーは下の OnTabsChanged で描き直す）
    if (model_.ActiveId() == tabId) {
        KillTimer(owner_, kTimerLoading);
        DisplayHost(host);
        ui_->HideNotice();
        if (!startupMeasured_) {
            startupMeasured_ = true;
            double ms = ElapsedSinceProcessStartMs();
            LE_LOG_INFO(L"App", L"起動完了 %.0f ms（タブ %u）", ms, static_cast<unsigned>(model_.Count()));
            PerfLog::Instance().Write(L"startup", t->location.title, ms, -1);
        }
        if (switchTab_ == tabId && switchStart_ > 0) {
            PerfLog::Instance().Write(L"switch-load", t->location.title, NowMs() - switchStart_, -1);
            switchStart_ = 0;
        }
        ui_->OnActiveViewChanged();
    }
    ui_->OnTabsChanged();
    ui_->OnSessionDirty();
}

void TabController::OnHostNavigationFailed(ShellViewHost* host, PCIDLIST_ABSOLUTE, bool ours) {
    if (shuttingDown_) return;
    uint32_t tabId = pool_.TabOf(host);
    if (!tabId) return;
    Runtime& rt = Rt(tabId);
    if (!ours) rt.redirectPosted = false;
    if (ours && rt.pending.active && rt.pending.host == host) FailNav(tabId, E_FAIL);
}

void TabController::OnHostEnumDone(ShellViewHost* host) {
    if (shuttingDown_ || !PerfLog::Instance().Enabled()) return;
    uint32_t tabId = pool_.TabOf(host);
    const le::TabData* t = model_.Find(tabId);
    if (!t) return;
    PerfLog::Instance().Write(L"enumdone", t->location.title, NowMs() - Rt(tabId).lastStartMs, host->ItemCount());
}
