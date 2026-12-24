// LightExplorerCore: 接続できないタブの表示（TAB-12。設計書 4.16）
#include "Connection.h"
#include "Settings.h"
#include "StringUtil.h"

namespace le {

std::wstring ConnectionHostKey(const std::wstring& path) {
    if (IsUncPath(path)) {
        size_t end = path.find(L'\\', 2);
        return ToLower(path.substr(0, end));
    }
    if (path.size() >= 2 && iswalpha(path[0]) && path[1] == L':') {
        return std::wstring{static_cast<wchar_t>(towupper(path[0])), L':'};
    }
    return std::wstring();
}

bool IsUncServerOnly(const std::wstring& path) {
    if (!IsUncPath(path)) return false;
    size_t sep = path.find(L'\\', 2);
    return sep == std::wstring::npos || sep + 1 == path.size();
}

bool IsHostLevelNetworkError(DWORD error) {
    switch (error) {
    case 51:    // ERROR_REM_NOT_LIST
    case 53:    // ERROR_BAD_NETPATH（ネットワーク パスが見つかりません）
    case 54:    // ERROR_NETWORK_BUSY
    case 55:    // ERROR_DEV_NOT_EXIST
    case 58:    // ERROR_BAD_NET_RESP
    case 59:    // ERROR_UNEXP_NET_ERR
    case 64:    // ERROR_NETNAME_DELETED
    case 121:   // ERROR_SEM_TIMEOUT
    case 1203:  // ERROR_NO_NET_OR_BAD_PATH
    case 1222:  // ERROR_NO_NETWORK
    case 1225:  // ERROR_CONNECTION_REFUSED
    case 1231:  // ERROR_NETWORK_UNREACHABLE
    case 1232:  // ERROR_HOST_UNREACHABLE
    case 1234:  // ERROR_PORT_UNREACHABLE
    case 1236:  // ERROR_CONNECTION_ABORTED
    case 2250:  // ERROR_NOT_CONNECTED
        return true;
    default:
        return false;
    }
}

// ---- ネットワークの資格情報の入力（NAV-11。設計書 4.18）----
std::wstring UncShareRoot(const std::wstring& path) {
    if (!IsUncPath(path)) return std::wstring();
    size_t sep = path.find(L'\\', 2);
    if (sep == std::wstring::npos || sep == 2 || sep + 1 >= path.size()) return std::wstring();  // サーバー名だけ
    size_t end = path.find(L'\\', sep + 1);
    if (end == sep + 1) return std::wstring();  // 共有名が空（\\server\\x）
    return path.substr(0, end);
}

bool IsCredentialError(DWORD error, bool shareRoot) {
    switch (error) {
    case 86:    // ERROR_INVALID_PASSWORD
    case 1244:  // ERROR_NOT_AUTHENTICATED
    case 1326:  // ERROR_LOGON_FAILURE（ユーザー名またはパスワードが正しくありません）
    case 1327:  // ERROR_ACCOUNT_RESTRICTION
    case 1330:  // ERROR_PASSWORD_EXPIRED
    case 1331:  // ERROR_ACCOUNT_DISABLED
    case 1385:  // ERROR_LOGON_TYPE_NOT_GRANTED
    case 1907:  // ERROR_PASSWORD_MUST_CHANGE
    case 1909:  // ERROR_ACCOUNT_LOCKED_OUT
        return true;
    case 5:  // ERROR_ACCESS_DENIED
        return shareRoot;
    default:
        return false;
    }
}

DWORD Win32ErrorOf(HRESULT hr) {
    return (FAILED(hr) && HRESULT_FACILITY(hr) == FACILITY_WIN32) ? static_cast<DWORD>(HRESULT_CODE(hr)) : 0;
}

bool IsCredentialFailure(const std::wstring& path, HRESULT hr) {
    std::wstring root = UncShareRoot(path);
    if (root.empty()) return false;
    bool shareRoot = IEquals(path, root) || IEquals(path, root + L"\\");
    return IsCredentialError(Win32ErrorOf(hr), shareRoot);
}

bool ConnectionState::SetByNavigation(bool failed, double nowMs) {
    bool changed = offline_ != failed;
    offline_ = failed;
    decidedMs_ = nowMs;
    if (!failed) autoRetried_ = false;
    return changed;
}

void ConnectionState::Reset(double nowMs) {
    offline_ = false;
    decidedMs_ = nowMs;
    autoRetried_ = false;
}

ConnectionChange ConnectionState::ApplyCheck(bool reachable, double startedMs) {
    if (IsStale(startedMs)) return ConnectionChange::None;
    decidedMs_ = startedMs;
    if (offline_ == !reachable) return ConnectionChange::None;
    offline_ = !reachable;
    return offline_ ? ConnectionChange::BecameOffline : ConnectionChange::BecameOnline;
}

bool ConnectionState::TakeAutoRetry() {
    if (autoRetried_) return false;
    autoRetried_ = true;
    return true;
}

}  // namespace le
