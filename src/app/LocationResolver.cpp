// LightExplorer: ネットワーク上の場所の解析と到達確認、接続の確認（ワーカースレッド）
#include "LocationResolver.h"
#include "ShellLocation.h"

namespace {
struct Request {
    HWND notify;
    uint64_t id;
    std::wstring parsingName;
};

struct CheckRequest {
    HWND notify;
    std::wstring hostKey;
    std::vector<std::wstring> paths;
    double startedMs;
};
}  // namespace

HRESULT ProbeLocation(const std::wstring& parsingName, PidlPtr* pidl) {
    // ファイルシステムのパスは、フォルダの属性を読めるかで確かめる（サーバー名だけの UNC パスは属性を読めないため、解析で確かめる）
    if (IsFileSystemPath(parsingName) && !le::IsUncServerOnly(parsingName)) {
        if (GetFileAttributesW(parsingName.c_str()) == INVALID_FILE_ATTRIBUTES) {
            DWORD err = GetLastError();
            return HRESULT_FROM_WIN32(err != 0 ? err : ERROR_PATH_NOT_FOUND);
        }
        if (!pidl) return S_OK;
    }
    HRESULT hr = E_FAIL;
    PidlPtr parsed = ParseLocation(parsingName, &hr);
    if (!parsed) return FAILED(hr) ? hr : E_FAIL;
    if (pidl) *pidl = std::move(parsed);
    return S_OK;
}

uint64_t LocationResolver::Start(const std::wstring& parsingName) {
    uint64_t id = nextId_++;
    auto* req = new Request{notify_, id, parsingName};
    if (!TrySubmitThreadpoolCallback(Work, req, nullptr)) {
        // スレッドプールが使えない場合は、結果を失敗として返す
        auto* result = new ResolveResult();
        result->requestId = id;
        result->parsingName = parsingName;
        result->hr = HRESULT_FROM_WIN32(GetLastError());
        if (!PostMessageW(notify_, WM_APP_RESOLVED, 0, reinterpret_cast<LPARAM>(result))) delete result;
        delete req;
    }
    return id;
}

void CALLBACK LocationResolver::Work(PTP_CALLBACK_INSTANCE, void* context) {
    std::unique_ptr<Request> req(static_cast<Request*>(context));
    auto* result = new ResolveResult();
    result->requestId = req->id;
    result->parsingName = req->parsingName;
    HRESULT init = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    result->hr = ProbeLocation(req->parsingName, &result->pidl);
    if (SUCCEEDED(init)) CoUninitialize();
    if (!PostMessageW(req->notify, WM_APP_RESOLVED, 0, reinterpret_cast<LPARAM>(result))) delete result;
}

bool ConnectionChecker::Start(const std::wstring& hostKey, std::vector<std::wstring> paths, double startedMs) {
    if (paths.empty()) return false;
    auto* req = new CheckRequest{notify_, hostKey, std::move(paths), startedMs};
    if (!TrySubmitThreadpoolCallback(Work, req, nullptr)) {
        delete req;
        return false;
    }
    return true;
}

void CALLBACK ConnectionChecker::Work(PTP_CALLBACK_INSTANCE, void* context) {
    std::unique_ptr<CheckRequest> req(static_cast<CheckRequest*>(context));
    auto* result = new ConnectionCheckResult();
    result->hostKey = req->hostKey;
    result->startedMs = req->startedMs;
    HRESULT init = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    // サーバーそのものに接続できなかったら、同じサーバーの残りのフォルダは確かめずに同じ結果にする
    HRESULT hostFailure = S_OK;
    for (const auto& path : req->paths) {
        HRESULT hr = FAILED(hostFailure) ? hostFailure : ProbeLocation(path, nullptr);
        if (le::IsHostLevelNetworkError(le::Win32ErrorOf(hr))) hostFailure = hr;
        result->items.emplace_back(path, hr);
    }
    if (SUCCEEDED(init)) CoUninitialize();
    if (!PostMessageW(req->notify, WM_APP_CONNECTION, 0, reinterpret_cast<LPARAM>(result))) delete result;
}
