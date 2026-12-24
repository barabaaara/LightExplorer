// LightExplorer: UI Automation のプロバイダー（自前で描画する部品の中身を公開する）
//
// タブバーとアドレスバーは 1 つのウィンドウの中に複数の項目（タブ、パンくずの階層）を描いているため、
// そのままでは UI Automation から項目が見えない。IUiaOwner を実装した部品について、
// 項目を UI Automation の要素として公開する（設計書 11.2）。
#pragma once
#include "AppCommon.h"

#include <uiautomation.h>

// 部品の中の要素（kind 0 は部品そのもの。それ以外の意味は部品ごとに決める）
struct UiaNode {
    int kind = 0;
    int index = -1;
    bool IsRoot() const { return kind == 0; }
    bool operator==(const UiaNode& o) const { return kind == o.kind && index == o.index; }
};

// 部品から呼ぶ「操作」の通知（UI Automation からの操作は、この通知でメッセージ ループに戻してから行う）
// WPARAM: 下位 16 ビット＝kind、上位 16 ビット＝操作（kUiaActionInvoke など）、LPARAM: index
enum : UINT { WM_APP_UIA_ACTION = WM_APP + 50 };
enum : int { kUiaActionInvoke = 1, kUiaActionSelect = 2 };

class IUiaOwner {
public:
    virtual HWND UiaHwnd() const = 0;
    virtual std::vector<UiaNode> UiaChildren(const UiaNode& node) const = 0;
    virtual UiaNode UiaParent(const UiaNode& node) const = 0;
    virtual bool UiaValid(const UiaNode& node) const = 0;
    virtual long UiaControlType(const UiaNode& node) const = 0;
    virtual std::wstring UiaName(const UiaNode& node) const = 0;
    virtual std::wstring UiaAutomationId(const UiaNode& node) const = 0;
    virtual std::wstring UiaItemStatus(const UiaNode&) const { return std::wstring(); }
    // クライアント座標。見えていない要素は空の四角形
    virtual RECT UiaBounds(const UiaNode& node) const = 0;
    virtual UiaNode UiaHitTest(POINT clientPt) const = 0;
    virtual bool UiaCanInvoke(const UiaNode&) const { return false; }
    virtual bool UiaSelectable(const UiaNode&) const { return false; }
    virtual bool UiaSelected(const UiaNode&) const { return false; }
    virtual bool UiaHasValue(const UiaNode&) const { return false; }
    virtual std::wstring UiaValue(const UiaNode&) const { return std::wstring(); }

protected:
    ~IUiaOwner() = default;
};

// 部品が 1 つ持つ。WM_GETOBJECT の処理と、部品を破棄するときの切り離しを行う
class UiaHost {
public:
    UiaHost();
    ~UiaHost();
    UiaHost(const UiaHost&) = delete;
    UiaHost& operator=(const UiaHost&) = delete;

    void Attach(IUiaOwner* owner);
    // WM_GETOBJECT を処理したら true（result に戻り値）
    bool HandleGetObject(WPARAM wp, LPARAM lp, LRESULT* result);
    // 部品のウィンドウを破棄するとき（WM_DESTROY）に呼ぶ
    void Disconnect();

private:
    std::shared_ptr<IUiaOwner*> owner_;
    IRawElementProviderSimple* root_ = nullptr;
};
