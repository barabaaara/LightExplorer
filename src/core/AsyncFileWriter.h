// LightExplorerCore: ファイルをワーカースレッドで書く（RST-01・07、NAV-09。設計書 2.4・4.9・4.17）
// 同時に書くのは 1 つだけ。書き込み中に次の内容が来たら、書き終わってから最新の内容だけを書く（書き込みを積み重ねない）
#pragma once
#include "CoreCommon.h"

namespace le {

class AsyncFileWriter {
public:
    // 書き込みに失敗したときに、書いたスレッド（ふつうはワーカースレッド）で呼ばれる。ログの記録用
    using ErrorHandler = std::function<void(const std::wstring& path, DWORD error)>;

    // backupPath が空でなければ、置き換える前のファイルをそこへ残す（WriteTextFileAtomic）
    explicit AsyncFileWriter(std::wstring path, std::wstring backupPath = std::wstring(), ErrorHandler onError = nullptr)
        : path_(std::move(path)), backupPath_(std::move(backupPath)), onError_(std::move(onError)) {}
    // 書き込み中なら、終わるまで待つ（終了時は先に Flush で待ち、終わらなければこのオブジェクトを破棄しないこと）
    ~AsyncFileWriter();
    AsyncFileWriter(const AsyncFileWriter&) = delete;
    AsyncFileWriter& operator=(const AsyncFileWriter&) = delete;

    const std::wstring& Path() const { return path_; }
    // text を書く（すぐに戻る）。UTF-8（BOM 付き）・CRLF で、一時ファイルに書いてから置き換える（WriteTextFileAtomic）
    void Write(std::wstring text);
    // 渡した内容をすべて書き終わるまで待つ。timeoutMs 以内に終われば true（INFINITE も可）
    bool Flush(DWORD timeoutMs);
    // 最後に書いたときのエラー（0 は成功）と、書いた回数
    DWORD LastError() const;
    unsigned WriteCount() const;

private:
    static void CALLBACK Work(PTP_CALLBACK_INSTANCE instance, void* context);
    void Run();

    const std::wstring path_;
    const std::wstring backupPath_;
    const ErrorHandler onError_;
    mutable SRWLOCK lock_ = SRWLOCK_INIT;
    CONDITION_VARIABLE idle_ = CONDITION_VARIABLE_INIT;
    std::wstring pending_;
    bool hasPending_ = false;
    bool running_ = false;
    DWORD lastError_ = 0;
    unsigned writes_ = 0;
};

}  // namespace le
