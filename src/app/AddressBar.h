// LightExplorer: アドレスバー（パンくず表示と編集モード）
#pragma once
#include "AppCommon.h"
#include "ShellLocation.h"
#include "UiaProvider.h"

struct IAddressBarEvents {
    virtual void OnAddressCrumb(const le::Location& location) = 0;
    // 編集モードで Enter。true を返すと編集モードを終える
    virtual bool OnAddressSubmit(const std::wstring& text) = 0;
    virtual void OnAddressEditEnd() = 0;
    // 履歴の一覧で場所を選んだ（NAV-09。編集モードは終えてから呼ぶ）
    virtual void OnAddressHistory(const le::Location& location) = 0;

protected:
    ~IAddressBarEvents() = default;
};

class AddressBar : private IUiaOwner {
public:
    static void RegisterWindowClass();
    // historyListId：履歴の一覧のリスト ボックスのコントロール ID（UI Automation の識別名）
    bool Create(HWND parent, int controlId, int editId, int historyListId, IAddressBarEvents* events);
    HWND Hwnd() const { return hwnd_; }
    HWND EditHwnd() const { return edit_; }
    // crumbs: パンくず。editText: 編集モードで表示する文字列。suffix: 検索結果などの末尾の表示
    void SetContent(std::vector<CrumbInfo> crumbs, const std::wstring& editText, const std::wstring& suffix);
    void SetFonts(HFONT text, HFONT smallGlyph, UINT dpi);
    void BeginEdit();
    // 入力した文字のまま編集モードに戻る
    void ResumeEdit(const std::wstring& text);
    void EndEdit();
    bool IsEditing() const { return editing_; }
    // 編集用テキストボックスのキー入力（Enter / Esc、履歴の一覧の操作）。処理したら true
    bool HandleEditKey(const MSG& msg);

    // ---- 履歴の一覧（NAV-09。設計書 3.5）----
    // 一覧に出す履歴（持ち主は呼び出し元。AddressBar より長く生きること）
    void SetHistory(const le::AddressHistory* history) { history_ = history; }
    // 設定「アドレスバーの編集を始めたときに、移動した場所の履歴を表示する」
    void SetHistoryEnabled(bool enabled);
    void HideHistory();
    bool HistoryVisible() const;
    HWND HistoryPopupHwnd() const { return popup_; }
    HWND HistoryListHwnd() const { return list_; }

private:
    // ---- UI Automation（設計書 11.2）----
    enum : int { kUiaCrumb = 1, kUiaOverflow = 2 };
    HWND UiaHwnd() const override { return hwnd_; }
    std::vector<UiaNode> UiaChildren(const UiaNode& node) const override;
    UiaNode UiaParent(const UiaNode&) const override { return UiaNode{}; }
    bool UiaValid(const UiaNode& node) const override;
    long UiaControlType(const UiaNode& node) const override;
    std::wstring UiaName(const UiaNode& node) const override;
    std::wstring UiaAutomationId(const UiaNode& node) const override;
    RECT UiaBounds(const UiaNode& node) const override;
    UiaNode UiaHitTest(POINT clientPt) const override;
    bool UiaCanInvoke(const UiaNode& node) const override { return !node.IsRoot(); }
    bool UiaHasValue(const UiaNode& node) const override { return node.IsRoot(); }
    std::wstring UiaValue(const UiaNode&) const override { return editText_; }
    void OnUiaAction(int kind, int action, int index);

    static LRESULT CALLBACK Proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    LRESULT Handle(UINT msg, WPARAM wp, LPARAM lp);
    void Layout();
    void Paint(HDC dc, const RECT& rc);
    int HitCrumb(POINT pt) const;  // -1: なし、-2: 「«」
    void ShowHiddenMenu();
    void OpenEditor(const std::wstring& text);  // 入力欄に text を入れて表示し、すべて選択した状態にする
    int S(int px) const { return ScaleBy(px, dpi_); }

    // 履歴の一覧
    static LRESULT CALLBACK PopupProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    static LRESULT CALLBACK ListProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR ref);
    LRESULT HandlePopup(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    LRESULT HandleList(UINT msg, LPARAM lp);
    bool EnsurePopup();
    void ShowHistory();  // 今の絞り込みの文字で一覧を作り直して表示する（該当がなければ閉じる）
    void ToggleHistory();
    void PlaceHistory();
    void DrawHistoryItem(const DRAWITEMSTRUCT* di);
    int HistoryItemAt(LPARAM clientPt) const;  // -1: なし
    void MoveHistorySelection(WPARAM vk);
    void SelectHistory(int index);
    void OpenHistory(int index);
    void OnEditChanged();
    void SetEditText(const std::wstring& text);
    int RowHeight() const { return S(24); }

    HWND hwnd_ = nullptr;
    HWND edit_ = nullptr;
    IAddressBarEvents* events_ = nullptr;
    std::vector<CrumbInfo> crumbs_;
    std::wstring editText_;
    std::wstring suffix_;
    std::vector<RECT> crumbRects_;
    std::vector<int> crumbWidths_;
    RECT overflowRect_{};
    RECT suffixRect_{};
    size_t firstVisible_ = 0;
    HFONT font_ = nullptr;
    HFONT smallGlyphFont_ = nullptr;
    UINT dpi_ = 96;
    int hover_ = -1;
    bool tracking_ = false;
    bool editing_ = false;
    UiaHost uia_;

    // 履歴の一覧
    const le::AddressHistory* history_ = nullptr;
    bool historyEnabled_ = true;
    int listId_ = 0;
    HWND popup_ = nullptr;               // 一覧のウィンドウ（持ち主はメイン ウィンドウ。最初に表示するときに作り、使い回す）
    HWND list_ = nullptr;                // その中のリスト ボックス（オーナー描画）
    std::vector<le::Location> shown_;    // 表示中の項目（履歴の写し）
    std::wstring filter_;                // 絞り込みの文字（userTyped_ のときだけ使う）
    bool userTyped_ = false;             // 編集を始めてから、利用者が文字を変えた
    bool settingText_ = false;           // 自分で文字を設定している間（EN_CHANGE を無視する）
    int keySel_ = -1;                    // ↑↓ で選んだ行（マウスを乗せただけの行は含めない）
    int pressed_ = -1;                   // マウスで押した行
};
