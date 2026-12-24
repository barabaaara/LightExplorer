// LightExplorer: 表示エリアのお知らせ表示（フォルダを表示できないとき、接続中・読み込み中）と、
//                再起動をすすめるお知らせ欄（REL-05。設計書 3.10）
#pragma once
#include "AppCommon.h"

class NoticePanel {
public:
    static void RegisterWindowClass();
    // retryCommandId: ［再試行］を押したときに親へ送る WM_COMMAND の ID
    bool Create(HWND parent, int controlId, int retryCommandId);
    HWND Hwnd() const { return hwnd_; }
    void Show(const std::wstring& text, bool retry, const RECT& rc);
    void Hide();
    bool Visible() const { return visible_; }
    void SetBounds(const RECT& rc);
    void SetFont(HFONT font, UINT dpi);

private:
    static LRESULT CALLBACK Proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    LRESULT Handle(UINT msg, WPARAM wp, LPARAM lp);
    void LayoutButton();

    HWND hwnd_ = nullptr;
    HWND button_ = nullptr;
    int retryId_ = 0;
    std::wstring text_;
    bool retry_ = false;
    bool visible_ = false;
    HFONT font_ = nullptr;
    UINT dpi_ = 96;
};

// 操作バーと表示エリアの間に出す 1 行のお知らせ欄（文言、［再起動］、［閉じる］）
class InfoBar {
public:
    static void RegisterWindowClass();
    // actionId・closeId：ボタンを押したときに親へ送る WM_COMMAND の ID
    bool Create(HWND parent, int controlId, int actionId, int closeId);
    HWND Hwnd() const { return hwnd_; }
    void Show(const std::wstring& text);
    void Hide();
    bool Visible() const { return visible_; }
    // 表示中の高さ（表示していなければ 0）
    int Height() const;
    void SetBounds(int x, int y, int width);
    void SetFont(HFONT font, UINT dpi);

private:
    static LRESULT CALLBACK Proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    LRESULT Handle(UINT msg, WPARAM wp, LPARAM lp);
    void LayoutButtons();
    RECT TextRect() const;

    HWND hwnd_ = nullptr;
    HWND action_ = nullptr;
    HWND close_ = nullptr;
    int actionId_ = 0;
    int closeId_ = 0;
    std::wstring text_;
    bool visible_ = false;
    HFONT font_ = nullptr;
    UINT dpi_ = 96;
};
