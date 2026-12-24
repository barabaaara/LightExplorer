// LightExplorer: ネットワーク上の場所の解析と到達確認、接続の確認（ワーカースレッド）
#pragma once
#include "AppCommon.h"

// 場所に到達できるかを確かめる（ネットワークの応答を待つことがあるため、ワーカースレッドで呼ぶ）。
// ファイルシステムのパス（UNC は共有名まであるもの）はフォルダの属性を読み、それ以外は解析する。
// pidl を渡すと、解析した結果も返す
HRESULT ProbeLocation(const std::wstring& parsingName, PidlPtr* pidl);

struct ResolveResult {
    uint64_t requestId = 0;
    std::wstring parsingName;
    PidlPtr pidl;
    HRESULT hr = E_FAIL;
};

class LocationResolver {
public:
    // 結果は notifyWindow へ WM_APP_RESOLVED（LPARAM: ResolveResult*。受け取った側が delete する）で届く
    void Init(HWND notifyWindow) { notify_ = notifyWindow; }
    uint64_t Start(const std::wstring& parsingName);

private:
    static void CALLBACK Work(PTP_CALLBACK_INSTANCE instance, void* context);
    HWND notify_ = nullptr;
    uint64_t nextId_ = 1;
};

// 接続の確認の結果（TAB-12。設計書 4.16）
struct ConnectionCheckResult {
    std::wstring hostKey;    // サーバー（ドライブ）
    double startedMs = 0;    // 確認を始めた時刻
    std::vector<std::pair<std::wstring, HRESULT>> items;  // フォルダの解析名と結果
};

// 接続の確認（TAB-12。設計書 4.16）：同じサーバーのフォルダをまとめて、ワーカースレッドで 1 つずつ確かめる
class ConnectionChecker {
public:
    // 結果は notifyWindow へ WM_APP_CONNECTION（LPARAM: ConnectionCheckResult*。受け取った側が delete する）で届く
    void Init(HWND notifyWindow) { notify_ = notifyWindow; }
    // 始められなかったときは false
    bool Start(const std::wstring& hostKey, std::vector<std::wstring> paths, double startedMs);

private:
    static void CALLBACK Work(PTP_CALLBACK_INSTANCE instance, void* context);
    HWND notify_ = nullptr;
};
