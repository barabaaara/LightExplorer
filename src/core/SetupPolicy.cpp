// LightExplorerCore: 配布用のファイル（インストーラ）の判定と、版数の比較（ENV-03・08。設計書 3.12、4.12）
#include "SetupPolicy.h"
#include "StringUtil.h"

namespace le {

bool IsSetupFileName(std::wstring_view path) {
    size_t pos = path.find_last_of(L"\\/");
    std::wstring_view name = pos == std::wstring_view::npos ? path : path.substr(pos + 1);
    if (!IStartsWith(name, L"LightExplorer")) return false;
    return ToLower(std::wstring(name)).find(L"setup") != std::wstring::npos;
}

bool ParseVersion(std::wstring_view s, Version* v) {
    s = TrimView(s);
    Version r;
    size_t pos = 0;
    for (int i = 0; i < 4; ++i) {
        size_t start = pos;
        int value = 0;
        while (pos < s.size() && s[pos] >= L'0' && s[pos] <= L'9') {
            value = value * 10 + (s[pos] - L'0');
            if (value > 65535) return false;  // exe の版数情報で表せる範囲
            ++pos;
        }
        if (pos == start) return false;  // 数字がない
        r.part[i] = value;
        if (pos == s.size()) {
            *v = r;
            return true;
        }
        if (s[pos] != L'.') return false;
        ++pos;
    }
    return false;  // 5 個以上
}

int CompareVersions(const Version& a, const Version& b) {
    for (int i = 0; i < 4; ++i) {
        if (a.part[i] != b.part[i]) return a.part[i] < b.part[i] ? -1 : 1;
    }
    return 0;
}

SetupKind DecideSetupKind(bool installed, std::wstring_view installedVersion, std::wstring_view newVersion) {
    if (!installed) return SetupKind::Install;
    Version oldV, newV;
    if (!ParseVersion(installedVersion, &oldV) || !ParseVersion(newVersion, &newV)) return SetupKind::Update;
    int c = CompareVersions(oldV, newV);
    if (c == 0) return SetupKind::Reinstall;
    return c < 0 ? SetupKind::Update : SetupKind::Downgrade;
}

}  // namespace le
