// LightExplorer: 貼り付けによるコピー等を別スレッドで動かす（クリップボードのデータを非同期モードにする）
#include "ClipboardAsync.h"

namespace ClipboardAsync {
namespace {

const wchar_t kModule[] = L"Clipboard";
const wchar_t kListenerClass[] = L"LightExplorer.ClipboardListener";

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
    STDMETHODIMP SetData(FORMATETC* fe, STGMEDIUM* sm, BOOL release) override { return inner_->SetData(fe, sm, release); }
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

private:
    ~AsyncDataObject() { inner_->Release(); }

    LONG ref_ = 1;
    LONG operations_ = 0;
    IDataObject* inner_;
};

HWND g_listener = nullptr;
HWINEVENTHOOK g_menuHook = nullptr;
IDataObject* g_placed = nullptr;  // 最後にクリップボードへ置き直した入れ物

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
    IDataObject* wrapper = new AsyncDataObject(inner);
    inner->Release();
    HRESULT hr = OleSetClipboard(wrapper);
    if (SUCCEEDED(hr)) {
        if (g_placed) g_placed->Release();
        g_placed = wrapper;  // 参照を引き継ぐ
        LE_LOG_INFO(kModule, L"%ls: クリップボードのデータを非同期モードの入れ物で置き直しました", trigger);
    } else {
        wrapper->Release();
        LE_LOG_WARN(kModule, L"%ls: クリップボードのデータを置き直せません (hr=0x%08lX)", trigger,
                    static_cast<unsigned long>(hr));
    }
}

// pasting: 貼り付けの直前（非同期モードにできなければ入れ物で置き直す）
void EnsureAsync(const wchar_t* trigger, bool pasting) {
    bool ours = ClipboardIsOurs();
    if (!pasting && !ours) return;  // コピーの時点では、ほかのアプリのデータには手を付けない
    IDataObject* clip = nullptr;
    if (FAILED(OleGetClipboard(&clip)) || !clip) return;
    IDataObjectAsyncCapability* async = nullptr;
    if (SUCCEEDED(clip->QueryInterface(__uuidof(IDataObjectAsyncCapability), reinterpret_cast<void**>(&async))) &&
        async) {
        BOOL mode = FALSE;
        async->GetAsyncMode(&mode);
        if (!mode && ours) {
            async->SetAsyncMode(TRUE);
            async->GetAsyncMode(&mode);
            if (mode) LE_LOG_INFO(kModule, L"%ls: クリップボードのデータを非同期モードにしました", trigger);
        }
        if (!mode && pasting) PlaceAsyncWrapper(clip, async, trigger);
        async->Release();
    }
    clip->Release();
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
    if (g_placed) {
        // 置き直したデータは LightExplorer の終了とともに消えるため、終了後も貼り付けられるよう書き出しておく
        if (OleIsCurrentClipboard(g_placed) == S_OK) {
            HRESULT hr = OleFlushClipboard();
            if (FAILED(hr)) LE_LOG_WARN(kModule, L"クリップボードを書き出せません (hr=0x%08lX)", static_cast<unsigned long>(hr));
        }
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
