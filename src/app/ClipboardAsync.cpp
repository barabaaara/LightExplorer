// LightExplorer: クリップボードの扱い（貼り付けによるコピー等を別スレッドで動かす、終了後も貼り付けられるようにする）
#include "ClipboardAsync.h"
#include "Diagnostics.h"

namespace ClipboardAsync {
namespace {

const wchar_t kModule[] = L"Clipboard";
const wchar_t kListenerClass[] = L"LightExplorer.ClipboardListener";
const int kClipboardRetries = 5;         // 終了時、ほかのアプリがクリップボードを使用中のときにやり直す回数（全体で）
const DWORD kClipboardRetryWaitMs = 50;  // やり直すまでの待ち時間

// ---- クリップボードの形式 ----
CLIPFORMAT RegisterFormat(const wchar_t* name) { return static_cast<CLIPFORMAT>(RegisterClipboardFormatW(name)); }
CLIPFORMAT ShellIdListFormat() {
    static const CLIPFORMAT cf = RegisterFormat(CFSTR_SHELLIDLIST);
    return cf;
}
CLIPFORMAT PreferredEffectFormat() {
    static const CLIPFORMAT cf = RegisterFormat(CFSTR_PREFERREDDROPEFFECT);
    return cf;
}
CLIPFORMAT PasteSucceededFormat() {
    static const CLIPFORMAT cf = RegisterFormat(CFSTR_PASTESUCCEEDED);
    return cf;
}
// LightExplorer が終了時に書き出したデータの目印
CLIPFORMAT SavedFilesFormat() {
    static const CLIPFORMAT cf = RegisterFormat(L"LightExplorer.SavedFiles");
    return cf;
}

FORMATETC GlobalFormat(CLIPFORMAT cf) { return FORMATETC{cf, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL}; }

HGLOBAL CopyGlobal(HGLOBAL src) {
    SIZE_T size = src ? GlobalSize(src) : 0;
    if (size == 0) return nullptr;
    HGLOBAL dst = GlobalAlloc(GMEM_MOVEABLE, size);
    if (!dst) return nullptr;
    const void* from = GlobalLock(src);
    void* to = GlobalLock(dst);
    bool ok = from && to;
    if (ok) memcpy(to, from, size);
    if (to) GlobalUnlock(dst);
    if (from) GlobalUnlock(src);
    if (!ok) {
        GlobalFree(dst);
        return nullptr;
    }
    return dst;
}

bool ReadDword(const STGMEDIUM& sm, DWORD* value) {
    if (sm.tymed != TYMED_HGLOBAL || !sm.hGlobal || GlobalSize(sm.hGlobal) < sizeof(DWORD)) return false;
    const void* p = GlobalLock(sm.hGlobal);
    if (!p) return false;
    memcpy(value, p, sizeof(DWORD));
    GlobalUnlock(sm.hGlobal);
    return true;
}

// データに入っている DWORD の値（なければ 0）
DWORD DwordOf(IDataObject* data, CLIPFORMAT cf) {
    FORMATETC fe = GlobalFormat(cf);
    STGMEDIUM sm{};
    DWORD value = 0;
    if (FAILED(data->GetData(&fe, &sm))) return 0;
    if (!ReadDword(sm, &value)) value = 0;
    ReleaseStgMedium(&sm);
    return value;
}

// 書き出し用のデータ：ファイルの場所、コピーか切り取りか、目印だけを持つ（設計書 4.21 の表）
class FileClipData final : public IDataObject {
public:
    // src から必要な情報だけを写し取る。ファイルの場所を含まなければ空
    static ComPtr<FileClipData> From(IDataObject* src) {
        ComPtr<FileClipData> data;
        *data.put() = new FileClipData();
        bool drop = data->CopyFrom(src, CF_HDROP);
        bool idList = data->CopyFrom(src, ShellIdListFormat());
        if (!drop && !idList) return ComPtr<FileClipData>();
        data->CopyFrom(src, PreferredEffectFormat());
        if (HGLOBAL mark = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, sizeof(DWORD))) data->Put(SavedFilesFormat(), mark);
        return data;
    }
    FileClipData(const FileClipData&) = delete;
    FileClipData& operator=(const FileClipData&) = delete;

    bool Has(CLIPFORMAT cf) const { return Find(cf) != nullptr; }
    // ファイル・フォルダの数
    UINT Count() const {
        if (HGLOBAL drop = Find(CF_HDROP)) return DragQueryFileW(static_cast<HDROP>(drop), 0xFFFFFFFF, nullptr, 0);
        HGLOBAL list = Find(ShellIdListFormat());
        const auto* ida = list ? static_cast<const CIDA*>(GlobalLock(list)) : nullptr;
        if (!ida) return 0;
        UINT count = ida->cidl;
        GlobalUnlock(list);
        return count;
    }

    // IUnknown
    STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == IID_IUnknown || riid == IID_IDataObject) {
            *ppv = static_cast<IDataObject*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return static_cast<ULONG>(InterlockedIncrement(&ref_)); }
    STDMETHODIMP_(ULONG) Release() override {
        LONG r = InterlockedDecrement(&ref_);
        if (r == 0) delete this;
        return static_cast<ULONG>(r);
    }

    // IDataObject
    STDMETHODIMP GetData(FORMATETC* fe, STGMEDIUM* sm) override {
        if (!fe || !sm) return E_POINTER;
        *sm = STGMEDIUM{};
        HRESULT hr = QueryGetData(fe);
        if (hr != S_OK) return hr;
        HGLOBAL copy = CopyGlobal(Find(fe->cfFormat));
        if (!copy) return E_OUTOFMEMORY;
        sm->tymed = TYMED_HGLOBAL;
        sm->hGlobal = copy;
        return S_OK;
    }
    STDMETHODIMP GetDataHere(FORMATETC*, STGMEDIUM*) override { return E_NOTIMPL; }
    STDMETHODIMP QueryGetData(FORMATETC* fe) override {
        if (!fe) return E_POINTER;
        if (!Find(fe->cfFormat)) return DV_E_FORMATETC;
        if (!(fe->tymed & TYMED_HGLOBAL)) return DV_E_TYMED;
        if (fe->dwAspect != DVASPECT_CONTENT) return DV_E_DVASPECT;
        return S_OK;
    }
    STDMETHODIMP GetCanonicalFormatEtc(FORMATETC*, FORMATETC* out) override {
        if (!out) return E_POINTER;
        out->ptd = nullptr;
        return E_NOTIMPL;
    }
    // 貼り付け先が結果（移動したかどうかなど）を書き込めるように受け取る
    STDMETHODIMP SetData(FORMATETC* fe, STGMEDIUM* sm, BOOL release) override {
        if (!fe || !sm) return E_POINTER;
        if (fe->tymed != TYMED_HGLOBAL || sm->tymed != TYMED_HGLOBAL) return DV_E_TYMED;
        HGLOBAL copy = CopyGlobal(sm->hGlobal);
        if (!copy) return E_OUTOFMEMORY;
        Put(fe->cfFormat, copy);
        if (release) ReleaseStgMedium(sm);
        return S_OK;
    }
    STDMETHODIMP EnumFormatEtc(DWORD direction, IEnumFORMATETC** e) override {
        if (!e) return E_POINTER;
        *e = nullptr;
        if (direction != DATADIR_GET) return E_NOTIMPL;
        std::vector<FORMATETC> formats;
        for (const auto& item : items_) formats.push_back(GlobalFormat(item.first));
        return SHCreateStdEnumFmtEtc(static_cast<UINT>(formats.size()), formats.data(), e);
    }
    STDMETHODIMP DAdvise(FORMATETC*, DWORD, IAdviseSink*, DWORD*) override { return OLE_E_ADVISENOTSUPPORTED; }
    STDMETHODIMP DUnadvise(DWORD) override { return OLE_E_ADVISENOTSUPPORTED; }
    STDMETHODIMP EnumDAdvise(IEnumSTATDATA**) override { return OLE_E_ADVISENOTSUPPORTED; }

private:
    FileClipData() = default;
    ~FileClipData() {
        for (auto& item : items_) GlobalFree(item.second);
    }
    HGLOBAL Find(CLIPFORMAT cf) const {
        for (const auto& item : items_) {
            if (item.first == cf) return item.second;
        }
        return nullptr;
    }
    // data の持ち主になる
    void Put(CLIPFORMAT cf, HGLOBAL data) {
        for (auto& item : items_) {
            if (item.first != cf) continue;
            GlobalFree(item.second);
            item.second = data;
            return;
        }
        items_.emplace_back(cf, data);
    }
    bool CopyFrom(IDataObject* src, CLIPFORMAT cf) {
        FORMATETC fe = GlobalFormat(cf);
        STGMEDIUM sm{};
        if (FAILED(src->GetData(&fe, &sm))) return false;
        HGLOBAL copy = sm.tymed == TYMED_HGLOBAL ? CopyGlobal(sm.hGlobal) : nullptr;
        ReleaseStgMedium(&sm);
        if (!copy) return false;
        Put(cf, copy);
        return true;
    }

    LONG ref_ = 1;
    std::vector<std::pair<CLIPFORMAT, HGLOBAL>> items_;
};

// クリップボードにあるファイルの情報のうち、files に写し取れていないものがあるか（ほかのアプリが使用中だと、読めないことがある）
bool FilesIncomplete(const FileClipData* files) {
    auto missing = [&](CLIPFORMAT cf) { return IsClipboardFormatAvailable(cf) && !(files && files->Has(cf)); };
    return missing(CF_HDROP) || missing(ShellIdListFormat()) || (files && missing(PreferredEffectFormat()));
}

// 元のデータへ処理を回し、非同期モードだけを「常にオン」と答える入れ物
class AsyncDataObject final : public IDataObject, public IDataObjectAsyncCapability {
public:
    explicit AsyncDataObject(IDataObject* inner) : inner_(inner) { inner_->AddRef(); }
    AsyncDataObject(const AsyncDataObject&) = delete;
    AsyncDataObject& operator=(const AsyncDataObject&) = delete;

    // IUnknown
    STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == IID_IUnknown || riid == IID_IDataObject) {
            *ppv = static_cast<IDataObject*>(this);
        } else if (riid == __uuidof(IDataObjectAsyncCapability)) {
            *ppv = static_cast<IDataObjectAsyncCapability*>(this);
        } else {
            *ppv = nullptr;
            return E_NOINTERFACE;
        }
        AddRef();
        return S_OK;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return static_cast<ULONG>(InterlockedIncrement(&ref_)); }
    STDMETHODIMP_(ULONG) Release() override {
        LONG r = InterlockedDecrement(&ref_);
        if (r == 0) delete this;
        return static_cast<ULONG>(r);
    }

    // IDataObject（すべて元のデータへ回す）
    STDMETHODIMP GetData(FORMATETC* fe, STGMEDIUM* sm) override { return inner_->GetData(fe, sm); }
    STDMETHODIMP GetDataHere(FORMATETC* fe, STGMEDIUM* sm) override { return inner_->GetDataHere(fe, sm); }
    STDMETHODIMP QueryGetData(FORMATETC* fe) override { return inner_->QueryGetData(fe); }
    STDMETHODIMP GetCanonicalFormatEtc(FORMATETC* in, FORMATETC* out) override {
        return inner_->GetCanonicalFormatEtc(in, out);
    }
    STDMETHODIMP SetData(FORMATETC* fe, STGMEDIUM* sm, BOOL release) override {
        // 貼り付け先からの「移動が済んだ」という知らせを覚えておく（終了時に、移動済みのファイルを書き出さないため）
        DWORD effect = 0;
        if (fe && sm && fe->cfFormat == PasteSucceededFormat() && ReadDword(*sm, &effect) && (effect & DROPEFFECT_MOVE)) {
            moved_ = true;
        }
        return inner_->SetData(fe, sm, release);
    }
    STDMETHODIMP EnumFormatEtc(DWORD direction, IEnumFORMATETC** e) override { return inner_->EnumFormatEtc(direction, e); }
    STDMETHODIMP DAdvise(FORMATETC* fe, DWORD flags, IAdviseSink* sink, DWORD* connection) override {
        return inner_->DAdvise(fe, flags, sink, connection);
    }
    STDMETHODIMP DUnadvise(DWORD connection) override { return inner_->DUnadvise(connection); }
    STDMETHODIMP EnumDAdvise(IEnumSTATDATA** e) override { return inner_->EnumDAdvise(e); }

    // IDataObjectAsyncCapability（同時にいくつ貼り付けても、常に非同期で受け渡す）
    STDMETHODIMP SetAsyncMode(BOOL) override { return S_OK; }
    STDMETHODIMP GetAsyncMode(BOOL* async) override {
        if (!async) return E_POINTER;
        *async = TRUE;
        return S_OK;
    }
    STDMETHODIMP StartOperation(IBindCtx*) override {
        InterlockedIncrement(&operations_);
        return S_OK;
    }
    STDMETHODIMP InOperation(BOOL* inOperation) override {
        if (!inOperation) return E_POINTER;
        *inOperation = operations_ > 0;
        return S_OK;
    }
    STDMETHODIMP EndOperation(HRESULT, IBindCtx*, DWORD) override {
        if (InterlockedDecrement(&operations_) < 0) InterlockedExchange(&operations_, 0);
        return S_OK;
    }

    bool Moved() const { return moved_; }

private:
    ~AsyncDataObject() { inner_->Release(); }

    LONG ref_ = 1;
    LONG operations_ = 0;
    bool moved_ = false;
    IDataObject* inner_;
};

HWND g_listener = nullptr;
HWINEVENTHOOK g_menuHook = nullptr;
AsyncDataObject* g_placed = nullptr;  // 最後にクリップボードへ置き直した入れ物

// クリップボードのデータを置いたのが自分のプロセスか
bool ClipboardIsOurs() {
    HWND owner = GetClipboardOwner();
    if (!owner) return false;
    DWORD pid = 0;
    GetWindowThreadProcessId(owner, &pid);
    return pid == GetCurrentProcessId();
}

bool SameObject(IUnknown* a, IUnknown* b) {
    IUnknown* ua = nullptr;
    IUnknown* ub = nullptr;
    a->QueryInterface(IID_IUnknown, reinterpret_cast<void**>(&ua));
    b->QueryInterface(IID_IUnknown, reinterpret_cast<void**>(&ub));
    bool same = ua && ua == ub;
    if (ua) ua->Release();
    if (ub) ub->Release();
    return same;
}

// inner を非同期モードの入れ物で包んで、クリップボードに置く。what：ログに書く、データの種類
void PlaceWrapped(IDataObject* inner, const wchar_t* trigger, const wchar_t* what) {
    auto* wrapper = new AsyncDataObject(inner);
    HRESULT hr = OleSetClipboard(wrapper);
    if (SUCCEEDED(hr)) {
        if (g_placed) g_placed->Release();
        g_placed = wrapper;  // 参照を引き継ぐ
        LE_LOG_INFO(kModule, L"%ls: %lsを非同期モードの入れ物で置き直しました", trigger, what);
    } else {
        wrapper->Release();
        LE_LOG_WARN(kModule, L"%ls: %lsを置き直せません (hr=0x%08lX)", trigger, what, static_cast<unsigned long>(hr));
    }
}

// クリップボードのデータを、非同期モードの入れ物で包んで置き直す
void PlaceAsyncWrapper(IDataObject* clip, IDataObjectAsyncCapability* async, const wchar_t* trigger) {
    // 元のデータそのもの（OleGetClipboard が返す仲介役ではないもの）を取り出す
    IDataObject* inner = nullptr;
    if (FAILED(async->QueryInterface(IID_IDataObject, reinterpret_cast<void**>(&inner))) || !inner) {
        LE_LOG_WARN(kModule, L"%ls: 元のデータを取り出せません", trigger);
        return;
    }
    if (SameObject(clip, inner)) {
        // 仲介役しか取れない場合は包まない（置き直すと仲介役が入れ物自身を参照してしまうため）
        inner->Release();
        LE_LOG_WARN(kModule, L"%ls: 元のデータを取り出せないため、非同期モードにできません", trigger);
        return;
    }
    PlaceWrapped(inner, trigger, L"クリップボードのデータ");
    inner->Release();
}

// pasting: 貼り付けの直前（非同期モードにできなければ入れ物で置き直す）
void EnsureAsync(const wchar_t* trigger, bool pasting) {
    bool ours = ClipboardIsOurs();
    if (!pasting && !ours) return;  // コピーの時点では、ほかのアプリのデータには手を付けない
    IDataObject* clip = nullptr;
    if (FAILED(OleGetClipboard(&clip)) || !clip) return;
    IDataObjectAsyncCapability* async = nullptr;
    BOOL mode = FALSE;
    if (FAILED(clip->QueryInterface(__uuidof(IDataObjectAsyncCapability), reinterpret_cast<void**>(&async)))) async = nullptr;
    if (async) async->GetAsyncMode(&mode);
    if (pasting && !ours && !mode && IsClipboardFormatAvailable(SavedFilesFormat())) {
        // 前に終了した LightExplorer が書き出したデータ（実体だけで、非同期モードに対応しない）：同じ情報のデータを作って包む。
        // ほかのアプリが書き出したデータは、写し取らない形式の情報が失われるため、置き直さない
        ComPtr<FileClipData> files = FileClipData::From(clip);
        if (files && !FilesIncomplete(files.get())) PlaceWrapped(files.get(), trigger, L"前回の終了時に書き出したデータ");
    } else if (async) {
        if (!mode && ours) {
            async->SetAsyncMode(TRUE);
            async->GetAsyncMode(&mode);
            if (mode) LE_LOG_INFO(kModule, L"%ls: クリップボードのデータを非同期モードにしました", trigger);
        }
        if (!mode && pasting) PlaceAsyncWrapper(clip, async, trigger);
    }
    if (async) async->Release();
    clip->Release();
}

// ---- 終了時の書き出し（LST-09。設計書 4.21）----
// ms の間待つ。クリップボードを使用中のアプリが、LightExplorer のデータを取り出そうとしていることがあるため
// （リモートデスクトップのクリップボードの共有など）、待っている間も、その要求（送られてきたメッセージ）には応える
void WaitServingRequests(DWORD ms) {
    ULONGLONG end = GetTickCount64() + ms;
    for (;;) {
        MSG msg;
        PeekMessageW(&msg, nullptr, 0, 0, PM_NOREMOVE | PM_QS_SENDMESSAGE);
        ULONGLONG now = GetTickCount64();
        if (now >= end) return;
        MsgWaitForMultipleObjectsEx(0, nullptr, static_cast<DWORD>(end - now), QS_SENDMESSAGE, MWMO_INPUTAVAILABLE);
    }
}

// クリップボードの操作をする。失敗したら（ほかのアプリが使用中など）、少し待ってやり直す。retries：残りの回数
template <class F>
HRESULT WithRetry(int* retries, F op) {
    HRESULT hr = op();
    while (FAILED(hr) && *retries > 0) {
        --*retries;
        WaitServingRequests(kClipboardRetryWaitMs);
        hr = op();
    }
    return hr;
}

// 終了後も貼り付けられるように、クリップボードのデータの実体を書き出す。失敗しても、終了は止めない
void SaveOnExit() {
    double start = NowMs();
    le::ClipboardState state;
    state.wrapped = g_placed && OleIsCurrentClipboard(g_placed) == S_OK;
    state.ours = state.wrapped || ClipboardIsOurs();
    if (!state.ours) return;

    int retries = kClipboardRetries;
    ComPtr<IDataObject> clip;
    ComPtr<FileClipData> files;
    HRESULT hr = WithRetry(&retries, [&]() -> HRESULT {
        HRESULT r = OleGetClipboard(clip.put());
        if (FAILED(r)) return r;
        files = FileClipData::From(clip.get());
        return FilesIncomplete(files.get()) ? CLIPBRD_E_CANT_OPEN : S_OK;
    });
    if (FAILED(hr)) {
        // 一部だけを書き出すと、切り取りがコピーになるなど、違う結果になるおそれがあるため、書き出さない
        LE_LOG_WARN(kModule, L"終了時に、クリップボードのデータを読み取れません (hr=0x%08lX)", static_cast<unsigned long>(hr));
        return;
    }
    state.hasFiles = static_cast<bool>(files);
    DWORD effect = DwordOf(files ? static_cast<IDataObject*>(files.get()) : clip.get(), PreferredEffectFormat());
    state.cut = (effect & DROPEFFECT_MOVE) && !(effect & DROPEFFECT_COPY);
    if (state.cut) {
        state.moved = (state.wrapped && g_placed->Moved()) || (DwordOf(clip.get(), PasteSucceededFormat()) & DROPEFFECT_MOVE);
        ComPtr<IDataObjectAsyncCapability> async;
        BOOL inOperation = FALSE;
        if (SUCCEEDED(clip.As(async)) && async && SUCCEEDED(async->InOperation(&inOperation))) state.inOperation = inOperation != FALSE;
    }
    clip.reset();

    switch (le::DecideClipboardOnExit(state)) {
    case le::ClipboardExitAction::None:
        return;
    case le::ClipboardExitAction::Clear:
        hr = WithRetry(&retries, [] { return OleSetClipboard(nullptr); });
        if (SUCCEEDED(hr)) LE_LOG_INFO(kModule, L"切り取ったファイルは移動済み（または移動中）のため、クリップボードを空にしました");
        break;
    case le::ClipboardExitAction::SaveFiles:
        hr = WithRetry(&retries, [&] { return OleSetClipboard(files.get()); });
        if (SUCCEEDED(hr)) hr = WithRetry(&retries, [] { return OleFlushClipboard(); });
        if (SUCCEEDED(hr)) {
            double ms = NowMs() - start;
            UINT count = files->Count();
            const wchar_t* kind = state.cut ? L"切り取り" : L"コピー";
            LE_LOG_INFO(kModule, L"終了後も貼り付けられるように、クリップボードに書き出しました（%ls、%u 件、%.0f ミリ秒）", kind, count, ms);
            PerfLog::Instance().Write(L"clipboard-save", kind, ms, static_cast<int>(count));
        }
        break;
    case le::ClipboardExitAction::SaveAll:
        hr = WithRetry(&retries, [] { return OleFlushClipboard(); });
        if (SUCCEEDED(hr)) LE_LOG_INFO(kModule, L"終了後も貼り付けられるように、クリップボードにそのまま書き出しました（ファイル以外のデータ）");
        break;
    }
    if (FAILED(hr)) LE_LOG_WARN(kModule, L"終了時に、クリップボードに書き出せません (hr=0x%08lX)", static_cast<unsigned long>(hr));
}

LRESULT CALLBACK ListenerProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_CLIPBOARDUPDATE) {
        EnsureAsync(L"コピー／切り取り", false);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

// 自分のプロセスでメニューが開いたときに、メイン ウィンドウのスレッドで呼ばれる
void CALLBACK OnWinEvent(HWINEVENTHOOK, DWORD event, HWND, LONG, LONG, DWORD, DWORD) {
    if (event == EVENT_SYSTEM_MENUPOPUPSTART) EnsureAsync(L"右クリック メニュー", true);
}

}  // namespace

void Start() {
    if (g_listener) return;
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = ListenerProc;
    wc.hInstance = g_hInst;
    wc.lpszClassName = kListenerClass;
    RegisterClassExW(&wc);
    g_listener = CreateWindowExW(0, kListenerClass, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, g_hInst, nullptr);
    if (!g_listener || !AddClipboardFormatListener(g_listener)) {
        LE_LOG_WARN(kModule, L"クリップボードの見張りを始められません (エラー %lu)", GetLastError());
    }
    g_menuHook = SetWinEventHook(EVENT_SYSTEM_MENUPOPUPSTART, EVENT_SYSTEM_MENUPOPUPSTART, nullptr, OnWinEvent,
                                 GetCurrentProcessId(), 0, WINEVENT_OUTOFCONTEXT);
    if (!g_menuHook) LE_LOG_WARN(kModule, L"メニューの見張りを始められません (エラー %lu)", GetLastError());
}

void OnMessage(const MSG& msg) {
    if (!g_listener || msg.message != WM_KEYDOWN) return;
    bool ctrl = IsKeyDown(VK_CONTROL);
    bool shift = IsKeyDown(VK_SHIFT);
    if (IsKeyDown(VK_MENU)) return;
    if (!((ctrl && msg.wParam == static_cast<WPARAM>('V')) || (shift && !ctrl && msg.wParam == VK_INSERT))) return;
    // アドレス バー・検索欄（文字の入力欄）での貼り付けは対象外
    HWND focus = GetFocus();
    if (focus && le::IEquals(ClassNameOf(focus), L"Edit")) return;
    EnsureAsync(L"貼り付けキー", true);
}

void Stop() {
    if (g_menuHook) {
        UnhookWinEvent(g_menuHook);
        g_menuHook = nullptr;
    }
    SaveOnExit();
    if (g_placed) {
        g_placed->Release();
        g_placed = nullptr;
    }
    if (g_listener) {
        RemoveClipboardFormatListener(g_listener);
        DestroyWindow(g_listener);
        g_listener = nullptr;
    }
}

}  // namespace ClipboardAsync
