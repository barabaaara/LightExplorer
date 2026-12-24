// LightExplorer: 診断用の処理（性能計測ログ、異常終了時の記録、資源の記録）
#pragma once
#include "AppCommon.h"

// 性能計測用ログ（起動オプション /perflog:<ファイル> を指定したときだけ書く）
class PerfLog {
public:
    static PerfLog& Instance();
    void Init(const std::wstring& path);
    bool Enabled() const { return !path_.empty(); }
    // op: 操作の種類、detail: 対象、ms: 所要時間、items: 項目数（不明なら -1）
    void Write(const wchar_t* op, const std::wstring& detail, double ms, int items = -1);

private:
    std::wstring path_;
};

// プロセス生成からの経過時間（起動時間の計測用）
double ElapsedSinceProcessStartMs();

// 異常終了時の記録（ミニダンプ）を logDir に残す
void InstallCrashHandler(const std::wstring& logDir);

// メモリ使用量とハンドル数をログに 1 行記録する（REL-03）
void LogResourceUsage(size_t tabCount, size_t viewCount);

// 今の資源の量（再起動のおすすめの判定用。REL-05）
le::ResourceSample CurrentResources();
