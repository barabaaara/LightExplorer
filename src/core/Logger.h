// LightExplorerCore: ログ（日付ごとのファイル、7 日で削除、1 日 10 MB まで）
#pragma once
#include "CoreCommon.h"
#include "StringUtil.h"

namespace le {

enum class LogLevel { Info, Warn, Error };

class Logger {
public:
    using Clock = std::function<SYSTEMTIME()>;

    static Logger& Instance();

    // dir: ログフォルダ。clock: 現在時刻の取得（単体テストで差し替える。省略時はローカル時刻）
    void Init(const std::wstring& dir, Clock clock = nullptr, uint64_t maxBytesPerDay = 10ull * 1024 * 1024,
              int keepDays = 7);
    void Write(LogLevel level, const wchar_t* module, const std::wstring& message);
    const std::wstring& Directory() const { return dir_; }
    std::wstring CurrentFilePath();
    // 古いログ（keepDays より前）を削除する。日付が変わったときと Init で呼ばれる
    void DeleteOldFiles();

private:
    Logger();
    SYSTEMTIME Now() const;
    void RollIfNeeded(const SYSTEMTIME& now);

    SRWLOCK lock_;
    std::wstring dir_;
    Clock clock_;
    uint64_t maxBytes_ = 0;
    int keepDays_ = 7;
    std::wstring currentDate_;  // YYYYMMDD
    uint64_t bytesToday_ = 0;
    bool limitNoticeWritten_ = false;
};

}  // namespace le

#define LE_LOG_INFO(module, ...) ::le::Logger::Instance().Write(::le::LogLevel::Info, module, ::le::Fmt(__VA_ARGS__))
#define LE_LOG_WARN(module, ...) ::le::Logger::Instance().Write(::le::LogLevel::Warn, module, ::le::Fmt(__VA_ARGS__))
#define LE_LOG_ERROR(module, ...) ::le::Logger::Instance().Write(::le::LogLevel::Error, module, ::le::Fmt(__VA_ARGS__))
