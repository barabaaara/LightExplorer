// LightExplorer: 多重起動の防止、起動中のウィンドウの検索と引数の受け渡し
#pragma once
#include "AppCommon.h"

class SingleInstance {
public:
    // key: 設定フォルダから作った識別子
    explicit SingleInstance(const std::wstring& key);
    ~SingleInstance();
    SingleInstance(const SingleInstance&) = delete;
    SingleInstance& operator=(const SingleInstance&) = delete;

    bool IsFirst() const { return first_; }
    void Release();

    static bool IsRunning(const std::wstring& key);
    // 起動中のメイン ウィンドウ（見つからなければ nullptr）
    static HWND FindMainWindow(const std::wstring& key);
    // 設定フォルダに関係なく、起動中のすべてのメイン ウィンドウ
    static std::vector<HWND> AllMainWindows();
    // 起動中のウィンドウへフォルダのパスを渡して前面に出す
    static bool Forward(const std::wstring& key, const std::wstring& path);
    // メイン ウィンドウに識別子を付ける（Forward で探すため）
    static void MarkWindow(HWND hwnd, const std::wstring& key);
    static void UnmarkWindow(HWND hwnd);
    // WM_COPYDATA の識別値
    static const ULONG_PTR kCopyDataId = 0x4C45;  // 'LE'

private:
    HANDLE mutex_ = nullptr;
    bool first_ = false;
};
