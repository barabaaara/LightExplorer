// LightExplorer 試作: サイドパネル（INameSpaceTreeControl を全タブで 1 つ共有する方式）
#pragma once
#include "common.h"

class MainWindow;

class SidePanel final : public INameSpaceTreeControlEvents {
public:
    explicit SidePanel(MainWindow* owner);

    HRESULT Create(HWND parent, const RECT& rc);
    void Destroy();
    void SetRect(const RECT& rc);

    // IUnknown
    STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override;
    STDMETHODIMP_(ULONG) AddRef() override;
    STDMETHODIMP_(ULONG) Release() override;

    // INameSpaceTreeControlEvents
    STDMETHODIMP OnItemClick(IShellItem* psi, NSTCEHITTEST nstceHitTest, NSTCECLICKTYPE nstceClickType) override;
    STDMETHODIMP OnPropertyItemCommit(IShellItem* psi) override;
    STDMETHODIMP OnItemStateChanging(IShellItem* psi, NSTCITEMSTATE nstcisMask, NSTCITEMSTATE nstcisState) override;
    STDMETHODIMP OnItemStateChanged(IShellItem* psi, NSTCITEMSTATE nstcisMask, NSTCITEMSTATE nstcisState) override;
    STDMETHODIMP OnSelectionChanged(IShellItemArray* psiaSelection) override;
    STDMETHODIMP OnKeyboardInput(UINT uMsg, WPARAM wParam, LPARAM lParam) override;
    STDMETHODIMP OnBeforeExpand(IShellItem* psi) override;
    STDMETHODIMP OnAfterExpand(IShellItem* psi) override;
    STDMETHODIMP OnBeginLabelEdit(IShellItem* psi) override;
    STDMETHODIMP OnEndLabelEdit(IShellItem* psi) override;
    STDMETHODIMP OnGetToolTip(IShellItem* psi, LPWSTR pszTip, int cchTip) override;
    STDMETHODIMP OnBeforeItemDelete(IShellItem* psi) override;
    STDMETHODIMP OnItemAdded(IShellItem* psi, BOOL fIsRoot) override;
    STDMETHODIMP OnItemDeleted(IShellItem* psi, BOOL fIsRoot) override;
    STDMETHODIMP OnBeforeContextMenu(IShellItem* psi, REFIID riid, void** ppv) override;
    STDMETHODIMP OnAfterContextMenu(IShellItem* psi, IContextMenu* pcmIn, REFIID riid, void** ppv) override;
    STDMETHODIMP OnBeforeStateImageChange(IShellItem* psi) override;
    STDMETHODIMP OnGetDefaultIconIndex(IShellItem* psi, int* piDefaultIcon, int* piOpenIcon) override;

private:
    ~SidePanel() = default;
    void AddRoot(const wchar_t* parsingName, NSTCROOTSTYLE style);

    LONG ref_ = 1;
    MainWindow* owner_;
    ComPtr<INameSpaceTreeControl> tree_;
    DWORD cookie_ = 0;
    HWND hwnd_ = nullptr;
    bool initializing_ = false;
};
