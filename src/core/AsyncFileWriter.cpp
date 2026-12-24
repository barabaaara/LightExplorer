// LightExplorerCore: ファイルをワーカースレッドで書く（RST-01・07、NAV-09。設計書 2.4・4.9・4.17）
#include "AsyncFileWriter.h"
#include "StringUtil.h"

namespace le {

AsyncFileWriter::~AsyncFileWriter() { Flush(INFINITE); }

void AsyncFileWriter::Write(std::wstring text) {
    bool start = false;
    AcquireSRWLockExclusive(&lock_);
    pending_ = std::move(text);
    hasPending_ = true;
    if (!running_) {
        running_ = true;
        start = true;
    }
    ReleaseSRWLockExclusive(&lock_);
    if (!start) return;  // 書き込み中：今の書き込みが終わった後に、最新の内容を書く
    // Windows のスレッドプールで書く。使えないときは、その場で書く
    if (!TrySubmitThreadpoolCallback(Work, this, nullptr)) Run();
}

void CALLBACK AsyncFileWriter::Work(PTP_CALLBACK_INSTANCE, void* context) { static_cast<AsyncFileWriter*>(context)->Run(); }

void AsyncFileWriter::Run() {
    for (;;) {
        std::wstring text;
        AcquireSRWLockExclusive(&lock_);
        if (!hasPending_) {
            // 書くものがなくなった。待っている Flush を起こしてから、ロックを放す（放した後はメンバーに触らない）
            running_ = false;
            WakeAllConditionVariable(&idle_);
            ReleaseSRWLockExclusive(&lock_);
            return;
        }
        text.swap(pending_);
        hasPending_ = false;
        ReleaseSRWLockExclusive(&lock_);
        DWORD err = 0;
        bool ok = WriteTextFileAtomic(path_, text, backupPath_, &err);
        if (ok) {
            err = 0;
        } else if (err == 0) {
            err = ERROR_WRITE_FAULT;
        }
        if (err != 0 && onError_) onError_(path_, err);
        AcquireSRWLockExclusive(&lock_);
        lastError_ = err;
        ++writes_;
        ReleaseSRWLockExclusive(&lock_);
    }
}

bool AsyncFileWriter::Flush(DWORD timeoutMs) {
    ULONGLONG deadline = timeoutMs == INFINITE ? 0 : GetTickCount64() + timeoutMs;
    AcquireSRWLockExclusive(&lock_);
    bool done = true;
    while (running_) {
        DWORD wait = INFINITE;
        if (timeoutMs != INFINITE) {
            ULONGLONG now = GetTickCount64();
            if (now >= deadline) {
                done = false;
                break;
            }
            wait = static_cast<DWORD>(deadline - now);
        }
        if (!SleepConditionVariableSRW(&idle_, &lock_, wait, 0) && GetLastError() != ERROR_TIMEOUT) {
            done = !running_;
            break;
        }
    }
    ReleaseSRWLockExclusive(&lock_);
    return done;
}

DWORD AsyncFileWriter::LastError() const {
    AcquireSRWLockShared(&lock_);
    DWORD e = lastError_;
    ReleaseSRWLockShared(&lock_);
    return e;
}

unsigned AsyncFileWriter::WriteCount() const {
    AcquireSRWLockShared(&lock_);
    unsigned n = writes_;
    ReleaseSRWLockShared(&lock_);
    return n;
}

}  // namespace le
