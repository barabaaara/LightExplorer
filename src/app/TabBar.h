// LightExplorer: タブバー（自前で描画。複数段／1 段と横スクロール、閉じるボタン、ロック表示、ドラッグでの並べ替え。設計書 3.3）
#pragma once
#include "AppCommon.h"
#include "UiaProvider.h"

struct TabBarItem {
    uint32_t id = 0;
    std::wstring title;
    std::wstring tooltip;
    bool locked = false;
    bool offline = false;    // フォルダを表示できない・接続できない（先頭に×印。TAB-12）
    std::wstring status;     // offline のときの状態の説明（「接続できません」など。UI Automation の項目の状態）
};

enum class TabCommand { Close, CloseOthers, Duplicate, ToggleLock, Reopen };

// タブバーの見た目の設定（設計書 3.3・3.8）
struct TabBarStyle {
    bool singleRow = false;            // 1 段で表示して横にスクロールする（false は複数段に折り返す。TAB-08）
    bool closeAlways = true;           // 閉じるボタンを、ロック中でないすべてのタブに表示する（TAB-02）
    COLORREF lockColor = CLR_INVALID;  // 鍵アイコンの色（CLR_INVALID は灰色 COLOR_GRAYTEXT。VIEW-07）
};

struct ITabBarEvents {
    virtual void OnTabBarSelect(uint32_t id) = 0;
    virtual void OnTabBarClose(uint32_t id) = 0;
    virtual void OnTabBarMove(uint32_t id, size_t insertBefore) = 0;
    virtual void OnTabBarNewTab() = 0;
    virtual void OnTabBarCommand(uint32_t id, TabCommand command) = 0;
    virtual bool OnTabBarCanReopen() = 0;

protected:
    ~ITabBarEvents() = default;
};

class TabBar : private IUiaOwner {
public:
    static void RegisterWindowClass();
    bool Create(HWND parent, int controlId, ITabBarEvents* events);
    HWND Hwnd() const { return hwnd_; }
    void SetItems(std::vector<TabBarItem> items, uint32_t activeId);
    void SetFonts(HFONT text, HFONT glyph, HFONT smallGlyph, UINT dpi);
    // 指定した幅のときの高さ（段数 × タブの高さ）
    int HeightForWidth(int width);
    // 選択中のタブの上の線の色（CLR_INVALID は Windows の強調色）
    void SetLineColor(COLORREF color);
    // 表示方法・閉じるボタン・鍵アイコンの色（変えたら HeightForWidth で高さを取り直す）
    void SetStyle(const TabBarStyle& style);

private:
    // ---- UI Automation（設計書 11.2）----
    enum : int { kUiaTab = 1, kUiaClose = 2, kUiaPlus = 3, kUiaScrollLeft = 4, kUiaScrollRight = 5, kUiaList = 6 };
    HWND UiaHwnd() const override { return hwnd_; }
    std::vector<UiaNode> UiaChildren(const UiaNode& node) const override;
    UiaNode UiaParent(const UiaNode& node) const override;
    bool UiaValid(const UiaNode& node) const override;
    long UiaControlType(const UiaNode& node) const override;
    std::wstring UiaName(const UiaNode& node) const override;
    std::wstring UiaAutomationId(const UiaNode& node) const override;
    std::wstring UiaItemStatus(const UiaNode& node) const override;
    RECT UiaBounds(const UiaNode& node) const override;
    UiaNode UiaHitTest(POINT clientPt) const override;
    bool UiaCanInvoke(const UiaNode& node) const override;
    bool UiaSelectable(const UiaNode& node) const override;
    bool UiaSelected(const UiaNode& node) const override;
    void OnUiaAction(int kind, int action, int index);

    enum class Part { None, Tab, Close, Plus, ScrollLeft, ScrollRight, List };
    struct Hit {
        Part part = Part::None;
        int index = -1;
        bool operator==(const Hit& o) const { return part == o.part && index == o.index; }
        bool operator!=(const Hit& o) const { return !(*this == o); }
    };

    static LRESULT CALLBACK Proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    LRESULT Handle(UINT msg, WPARAM wp, LPARAM lp);
    void MeasureTexts();  // まだ測っていないタブの文字の幅を測る
    void Layout(int width);
    void LayoutMultiRow(int width);
    void LayoutSingleRow(int width);
    // ---- 1 段の表示のスクロール（タブが収まらないときだけ働く）----
    bool Scrollable() const { return style_.singleRow && overflow_; }
    void ApplyScroll();                // scrollX_ に合わせてタブの位置を決め直す
    void ScrollTo(int x);              // 表示範囲の左端を x にする（範囲内に丸める）
    void ScrollStep(int direction);    // 「‹」「›」：隠れているタブ 1 つ分動かす
    void EnsureVisible(int index);     // そのタブが全部見える位置まで動かす
    void EnsureActiveVisible();
    RECT VisibleTabRect(size_t index) const;  // 表示範囲で切ったタブの位置（見えなければ空）
    void UpdateDragScroll(POINT pt);   // ドラッグ中に表示範囲の端へ近づいたら、その方向へ動かす
    void StopDragScroll();
    void StopRepeat();
    void ShowTabList();                // 「∨」：全タブのメニュー
    void Paint(HDC dc, const RECT& dirty);  // dirty：描き直す範囲（この中だけを描けばよい）
    Hit HitTest(POINT pt) const;
    RECT PartRect(const Hit& hit) const;  // その部品の、見えている範囲（なければ空）
    void SetHover(const Hit& hit);        // マウスの下の部品を変え、見た目が変わる部品だけを描き直す
    int IndexOf(uint32_t id) const;       // タブの位置（なければ -1）
    RECT CloseRect(const RECT& tab) const;
    size_t InsertIndexAt(POINT pt, RECT* indicator) const;
    void RebuildTooltips();
    void ShowContextMenu(int index, POINT screenPt);
    int S(int px) const { return ScaleBy(px, dpi_); }

    HWND hwnd_ = nullptr;
    HWND tooltip_ = nullptr;
    COLORREF lineColor_ = CLR_INVALID;
    TabBarStyle style_;
    ITabBarEvents* events_ = nullptr;
    std::vector<TabBarItem> items_;
    std::vector<int> textWidths_;
    std::vector<RECT> rects_;
    std::vector<int> widths_;    // 各タブの幅
    std::vector<int> offsets_;   // 1 段の表示で、表示範囲の左端（スクロール前）からの各タブの位置
    RECT plusRect_{};
    // 1 段の表示（タブが収まらないとき）：「‹」・表示範囲・「›」・「+」・「∨」の順に並ぶ
    bool overflow_ = false;
    int scrollX_ = 0;
    int maxScroll_ = 0;
    RECT stripRect_{};           // タブを並べる範囲
    RECT scrollLeftRect_{};
    RECT scrollRightRect_{};
    RECT listRect_{};
    int repeatDir_ = 0;          // 「‹」「›」を押し続けているときの向き
    int dragScrollDir_ = 0;      // ドラッグ中の自動スクロールの向き
    POINT dragPt_{};
    int rows_ = 1;
    int layoutWidth_ = -1;
    uint32_t activeId_ = 0;
    HFONT font_ = nullptr;
    HFONT glyphFont_ = nullptr;
    HFONT smallGlyphFont_ = nullptr;
    UINT dpi_ = 96;
    Hit hover_;
    Hit pressed_;
    bool tracking_ = false;
    bool dragging_ = false;
    int dragIndex_ = -1;
    POINT dragStart_{};
    size_t dropIndex_ = 0;
    RECT dropIndicator_{};
    int toolCount_ = 0;
    UiaHost uia_;
};
