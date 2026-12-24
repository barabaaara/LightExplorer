// LightExplorer: UI Automation のプロバイダー（自前で描画する部品の中身を公開する）
#include "UiaProvider.h"

#ifdef _MSC_VER
#pragma comment(lib, "uiautomationcore.lib")
#endif

namespace {

using OwnerRef = std::shared_ptr<IUiaOwner*>;

BSTR ToBstr(const std::wstring& s) { return SysAllocStringLen(s.c_str(), static_cast<UINT>(s.size())); }

class UiaElement final : public IRawElementProviderSimple,
                   public IRawElementProviderFragment,
                   public IRawElementProviderFragmentRoot,
                   public IInvokeProvider,
                   public ISelectionItemProvider,
                   public IValueProvider {
public:
    UiaElement(OwnerRef owner, UiaNode node) : owner_(std::move(owner)), node_(node) {}

    // ---- IUnknown ----
    IFACEMETHODIMP QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        *ppv = nullptr;
        if (riid == __uuidof(IUnknown) || riid == __uuidof(IRawElementProviderSimple)) {
            *ppv = static_cast<IRawElementProviderSimple*>(this);
        } else if (riid == __uuidof(IRawElementProviderFragment)) {
            *ppv = static_cast<IRawElementProviderFragment*>(this);
        } else if (riid == __uuidof(IRawElementProviderFragmentRoot) && node_.IsRoot()) {
            *ppv = static_cast<IRawElementProviderFragmentRoot*>(this);
        } else if (riid == __uuidof(IInvokeProvider)) {
            *ppv = static_cast<IInvokeProvider*>(this);
        } else if (riid == __uuidof(ISelectionItemProvider)) {
            *ppv = static_cast<ISelectionItemProvider*>(this);
        } else if (riid == __uuidof(IValueProvider)) {
            *ppv = static_cast<IValueProvider*>(this);
        } else {
            return E_NOINTERFACE;
        }
        AddRef();
        return S_OK;
    }
    IFACEMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&ref_); }
    IFACEMETHODIMP_(ULONG) Release() override {
        LONG r = InterlockedDecrement(&ref_);
        if (r == 0) delete this;
        return static_cast<ULONG>(r);
    }

    // ---- IRawElementProviderSimple ----
    IFACEMETHODIMP get_ProviderOptions(ProviderOptions* pRetVal) override {
        if (!pRetVal) return E_POINTER;
        *pRetVal = static_cast<ProviderOptions>(ProviderOptions_ServerSideProvider | ProviderOptions_UseComThreading);
        return S_OK;
    }
    IFACEMETHODIMP GetPatternProvider(PATTERNID patternId, IUnknown** pRetVal) override {
        if (!pRetVal) return E_POINTER;
        *pRetVal = nullptr;
        IUiaOwner* o = Owner();
        if (!o) return UIA_E_ELEMENTNOTAVAILABLE;
        if ((patternId == UIA_InvokePatternId && o->UiaCanInvoke(node_)) ||
            (patternId == UIA_SelectionItemPatternId && o->UiaSelectable(node_)) ||
            (patternId == UIA_ValuePatternId && o->UiaHasValue(node_))) {
            *pRetVal = static_cast<IRawElementProviderSimple*>(this);
            AddRef();
        }
        return S_OK;
    }
    IFACEMETHODIMP GetPropertyValue(PROPERTYID propertyId, VARIANT* pRetVal) override {
        if (!pRetVal) return E_POINTER;
        VariantInit(pRetVal);
        IUiaOwner* o = Owner();
        if (!o) return UIA_E_ELEMENTNOTAVAILABLE;
        switch (propertyId) {
        case UIA_ControlTypePropertyId:
            pRetVal->vt = VT_I4;
            pRetVal->lVal = o->UiaControlType(node_);
            break;
        case UIA_NamePropertyId:
            pRetVal->vt = VT_BSTR;
            pRetVal->bstrVal = ToBstr(o->UiaName(node_));
            break;
        case UIA_AutomationIdPropertyId:
            pRetVal->vt = VT_BSTR;
            pRetVal->bstrVal = ToBstr(o->UiaAutomationId(node_));
            break;
        case UIA_ItemStatusPropertyId: {
            std::wstring s = o->UiaItemStatus(node_);
            if (!s.empty()) {
                pRetVal->vt = VT_BSTR;
                pRetVal->bstrVal = ToBstr(s);
            }
            break;
        }
        case UIA_IsEnabledPropertyId:
            pRetVal->vt = VT_BOOL;
            pRetVal->boolVal = VARIANT_TRUE;
            break;
        case UIA_IsKeyboardFocusablePropertyId:
            if (!node_.IsRoot()) {
                pRetVal->vt = VT_BOOL;
                pRetVal->boolVal = VARIANT_FALSE;
            }
            break;
        case UIA_IsOffscreenPropertyId:
            if (!node_.IsRoot()) {
                RECT r = o->UiaBounds(node_);
                pRetVal->vt = VT_BOOL;
                pRetVal->boolVal = IsRectEmpty(&r) ? VARIANT_TRUE : VARIANT_FALSE;
            }
            break;
        case UIA_SelectionItemIsSelectedPropertyId:
            if (o->UiaSelectable(node_)) {
                pRetVal->vt = VT_BOOL;
                pRetVal->boolVal = o->UiaSelected(node_) ? VARIANT_TRUE : VARIANT_FALSE;
            }
            break;
        case UIA_ValueValuePropertyId:
            if (o->UiaHasValue(node_)) {
                pRetVal->vt = VT_BSTR;
                pRetVal->bstrVal = ToBstr(o->UiaValue(node_));
            }
            break;
        default:
            break;
        }
        return S_OK;
    }
    IFACEMETHODIMP get_HostRawElementProvider(IRawElementProviderSimple** pRetVal) override {
        if (!pRetVal) return E_POINTER;
        *pRetVal = nullptr;
        if (!node_.IsRoot()) return S_OK;
        IUiaOwner* o = Owner();
        if (!o) return UIA_E_ELEMENTNOTAVAILABLE;
        return UiaHostProviderFromHwnd(o->UiaHwnd(), pRetVal);
    }

    // ---- IRawElementProviderFragment ----
    IFACEMETHODIMP Navigate(NavigateDirection direction, IRawElementProviderFragment** pRetVal) override {
        if (!pRetVal) return E_POINTER;
        *pRetVal = nullptr;
        IUiaOwner* o = Owner();
        if (!o) return UIA_E_ELEMENTNOTAVAILABLE;
        UiaNode target;
        bool found = false;
        switch (direction) {
        case NavigateDirection_Parent:
            if (!node_.IsRoot()) {
                target = o->UiaParent(node_);
                found = true;
            }
            break;
        case NavigateDirection_FirstChild:
        case NavigateDirection_LastChild: {
            std::vector<UiaNode> c = o->UiaChildren(node_);
            if (!c.empty()) {
                target = direction == NavigateDirection_FirstChild ? c.front() : c.back();
                found = true;
            }
            break;
        }
        case NavigateDirection_NextSibling:
        case NavigateDirection_PreviousSibling: {
            if (node_.IsRoot()) break;
            std::vector<UiaNode> s = o->UiaChildren(o->UiaParent(node_));
            for (size_t i = 0; i < s.size(); ++i) {
                if (!(s[i] == node_)) continue;
                if (direction == NavigateDirection_NextSibling && i + 1 < s.size()) {
                    target = s[i + 1];
                    found = true;
                } else if (direction == NavigateDirection_PreviousSibling && i > 0) {
                    target = s[i - 1];
                    found = true;
                }
                break;
            }
            break;
        }
        default:
            break;
        }
        if (found) *pRetVal = new UiaElement(owner_, target);
        return S_OK;
    }
    IFACEMETHODIMP GetRuntimeId(SAFEARRAY** pRetVal) override {
        if (!pRetVal) return E_POINTER;
        *pRetVal = nullptr;
        if (node_.IsRoot()) return S_OK;  // 部品そのものは、ウィンドウの識別子を使う
        int ids[] = {UiaAppendRuntimeId, node_.kind, node_.index};
        SAFEARRAY* sa = SafeArrayCreateVector(VT_I4, 0, 3);
        if (!sa) return E_OUTOFMEMORY;
        for (LONG i = 0; i < 3; ++i) SafeArrayPutElement(sa, &i, &ids[i]);
        *pRetVal = sa;
        return S_OK;
    }
    IFACEMETHODIMP get_BoundingRectangle(UiaRect* pRetVal) override {
        if (!pRetVal) return E_POINTER;
        *pRetVal = UiaRect{};
        if (node_.IsRoot()) return S_OK;  // 部品そのものは、ウィンドウの位置を使う
        IUiaOwner* o = Owner();
        if (!o) return UIA_E_ELEMENTNOTAVAILABLE;
        RECT r = o->UiaBounds(node_);
        if (IsRectEmpty(&r)) return S_OK;
        POINT pt{r.left, r.top};
        ClientToScreen(o->UiaHwnd(), &pt);
        pRetVal->left = pt.x;
        pRetVal->top = pt.y;
        pRetVal->width = r.right - r.left;
        pRetVal->height = r.bottom - r.top;
        return S_OK;
    }
    IFACEMETHODIMP GetEmbeddedFragmentRoots(SAFEARRAY** pRetVal) override {
        if (!pRetVal) return E_POINTER;
        *pRetVal = nullptr;
        return S_OK;
    }
    IFACEMETHODIMP SetFocus() override { return S_OK; }
    IFACEMETHODIMP get_FragmentRoot(IRawElementProviderFragmentRoot** pRetVal) override {
        if (!pRetVal) return E_POINTER;
        *pRetVal = new UiaElement(owner_, UiaNode{});
        return S_OK;
    }

    // ---- IRawElementProviderFragmentRoot ----
    IFACEMETHODIMP ElementProviderFromPoint(double x, double y, IRawElementProviderFragment** pRetVal) override {
        if (!pRetVal) return E_POINTER;
        *pRetVal = nullptr;
        IUiaOwner* o = Owner();
        if (!o) return UIA_E_ELEMENTNOTAVAILABLE;
        POINT pt{static_cast<LONG>(x), static_cast<LONG>(y)};
        ScreenToClient(o->UiaHwnd(), &pt);
        *pRetVal = new UiaElement(owner_, o->UiaHitTest(pt));
        return S_OK;
    }
    IFACEMETHODIMP GetFocus(IRawElementProviderFragment** pRetVal) override {
        if (!pRetVal) return E_POINTER;
        *pRetVal = nullptr;
        return S_OK;
    }

    // ---- IInvokeProvider ----
    IFACEMETHODIMP Invoke() override { return Post(kUiaActionInvoke, Owner() && Owner()->UiaCanInvoke(node_)); }

    // ---- ISelectionItemProvider ----
    IFACEMETHODIMP Select() override { return Post(kUiaActionSelect, Owner() && Owner()->UiaSelectable(node_)); }
    IFACEMETHODIMP AddToSelection() override { return Select(); }
    IFACEMETHODIMP RemoveFromSelection() override { return UIA_E_INVALIDOPERATION; }
    IFACEMETHODIMP get_IsSelected(BOOL* pRetVal) override {
        if (!pRetVal) return E_POINTER;
        IUiaOwner* o = Owner();
        if (!o) return UIA_E_ELEMENTNOTAVAILABLE;
        *pRetVal = o->UiaSelected(node_) ? TRUE : FALSE;
        return S_OK;
    }
    IFACEMETHODIMP get_SelectionContainer(IRawElementProviderSimple** pRetVal) override {
        if (!pRetVal) return E_POINTER;
        *pRetVal = new UiaElement(owner_, UiaNode{});
        return S_OK;
    }

    // ---- IValueProvider（読み取り専用）----
    IFACEMETHODIMP SetValue(LPCWSTR) override { return UIA_E_INVALIDOPERATION; }
    IFACEMETHODIMP get_Value(BSTR* pRetVal) override {
        if (!pRetVal) return E_POINTER;
        IUiaOwner* o = Owner();
        if (!o) return UIA_E_ELEMENTNOTAVAILABLE;
        *pRetVal = ToBstr(o->UiaValue(node_));
        return S_OK;
    }
    IFACEMETHODIMP get_IsReadOnly(BOOL* pRetVal) override {
        if (!pRetVal) return E_POINTER;
        *pRetVal = TRUE;
        return S_OK;
    }

private:
    ~UiaElement() = default;

    // 部品が破棄されている、または要素がなくなっている（タブが閉じられたなど）ときは nullptr
    IUiaOwner* Owner() const {
        IUiaOwner* o = owner_ ? *owner_ : nullptr;
        if (!o || !IsWindow(o->UiaHwnd()) || !o->UiaValid(node_)) return nullptr;
        return o;
    }

    // 操作はメッセージ ループに戻してから行う（UI Automation の呼び出しの中で画面を作り替えないため）
    HRESULT Post(int action, bool allowed) {
        IUiaOwner* o = Owner();
        if (!o) return UIA_E_ELEMENTNOTAVAILABLE;
        if (!allowed) return UIA_E_INVALIDOPERATION;
        WPARAM wp = static_cast<WPARAM>((static_cast<unsigned>(action) << 16) | (static_cast<unsigned>(node_.kind) & 0xFFFF));
        PostMessageW(o->UiaHwnd(), WM_APP_UIA_ACTION, wp, static_cast<LPARAM>(node_.index));
        return S_OK;
    }

    LONG ref_ = 1;
    OwnerRef owner_;
    UiaNode node_;
};

}  // namespace

UiaHost::UiaHost() = default;

UiaHost::~UiaHost() { Disconnect(); }

void UiaHost::Attach(IUiaOwner* owner) { owner_ = std::make_shared<IUiaOwner*>(owner); }

bool UiaHost::HandleGetObject(WPARAM wp, LPARAM lp, LRESULT* result) {
    if (static_cast<long>(lp) != static_cast<long>(UiaRootObjectId) || !owner_ || !*owner_) return false;
    if (!root_) root_ = new UiaElement(owner_, UiaNode{});
    *result = UiaReturnRawElementProvider((*owner_)->UiaHwnd(), wp, lp, root_);
    return true;
}

void UiaHost::Disconnect() {
    if (owner_ && *owner_) {
        HWND hwnd = (*owner_)->UiaHwnd();
        *owner_ = nullptr;  // 作成済みの要素は、以降「利用できない」を返す
        if (root_) {
            if (IsWindow(hwnd)) UiaReturnRawElementProvider(hwnd, 0, 0, nullptr);
            UiaDisconnectProvider(root_);
        }
    }
    if (root_) {
        root_->Release();
        root_ = nullptr;
    }
}
