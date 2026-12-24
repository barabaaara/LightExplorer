// LightExplorer: プロセス参照（SetProcessReference）
//
// ファイル一覧部品（IExplorerBrowser）の貼り付け・ドラッグ＆ドロップ・削除などは、Windows 標準のコピー処理で動く。
// この処理は、ホストのプロセスが「プロセス参照」を登録していると別スレッドで実行され、登録がないと
// メイン ウィンドウのスレッド上で最後まで実行される（その間、本体を操作できない）。
// エクスプローラーと同じく参照を登録し、コピー中も本体を操作できるようにする。
// 別スレッドの処理は参照を AddRef して実行し、終わると Release する。終了時は、参照が 0 になる
// （実行中のコピー等が終わる）まで待ってからプロセスを終える。
#pragma once
#include "AppCommon.h"

class ProcessReference final : public IUnknown {
public:
    ProcessReference();
    ~ProcessReference();
    ProcessReference(const ProcessReference&) = delete;
    ProcessReference& operator=(const ProcessReference&) = delete;

    // SetProcessReference に登録する（OleInitialize の後に呼ぶ）
    void Register();
    // 自分の参照を手放し、ほかの参照（実行中のコピー等）がなくなるまでメッセージを処理しながら待つ。
    // 待ち終わったら登録を外す（OleUninitialize の前に呼ぶ）
    void ReleaseAndWait();

    // IUnknown
    STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override;
    STDMETHODIMP_(ULONG) AddRef() override;
    STDMETHODIMP_(ULONG) Release() override;

private:
    LONG ref_ = 1;  // 自分の参照
    bool registered_ = false;
    bool released_ = false;
    HANDLE done_ = nullptr;  // 参照が 0 になったら通知
};
