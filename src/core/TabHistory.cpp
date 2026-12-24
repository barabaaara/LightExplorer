// LightExplorerCore: タブの戻る/進む履歴の保存（RST-07。設計書 4.9・5.8）
#include "TabHistory.h"
#include "IniFile.h"
#include "StringUtil.h"

#include <map>

namespace le {

namespace {
const wchar_t kHeader[] = L"TabHistory";
const int kTabHistoryVersion = 1;

struct Entry {
    std::wstring path;
    std::wstring title;
    std::wstring search;
};

struct ParsedTab {
    std::wstring location;
    std::vector<Entry> back;     // 0 が最も新しい
    std::vector<Entry> forward;  // 0 が最も新しい
    bool used = false;
};

// v から改行を除いて out に加える（値に改行が入ると形式が壊れるため）
void AppendClean(std::wstring& out, const std::wstring& v) {
    if (v.find_first_of(L"\r\n") == std::wstring::npos) {
        out += v;
        return;
    }
    for (wchar_t c : v) {
        if (c != L'\r' && c != L'\n') out += c;
    }
}

// list は古い順（末尾が最も新しい）。ファイルには新しい順（0 が最も新しい）に書く。
// 件数が多く、フォルダを移動するたびに UI スレッドで呼ばれるため、途中の文字列を作らずに out へ直接つなげる
void AppendEntries(std::wstring& out, const wchar_t* prefix, const std::vector<Location>& list) {
    size_t n = std::min(list.size(), kMaxSavedHistory);
    for (size_t k = 0; k < n; ++k) {
        const Location& l = list[list.size() - 1 - k];
        const std::wstring num = std::to_wstring(k);
        auto line = [&](const wchar_t* field, const std::wstring& value) {
            out.append(prefix).append(field).append(num).append(1, L'=');
            AppendClean(out, value);
            out += L'\n';
        };
        line(L"", l.parsingName);
        line(L"Title", l.title);
        if (!l.searchKeyword.empty()) line(L"Search", l.searchKeyword);
    }
}

// 「Back12」のように prefix の後ろが数字だけのキーなら、その数（それ以外は -1）
int IndexOfKey(std::wstring_view key, std::wstring_view prefix) {
    if (key.size() <= prefix.size() || !IStartsWith(key, prefix)) return -1;
    int v = 0;
    for (size_t i = prefix.size(); i < key.size(); ++i) {
        if (key[i] < L'0' || key[i] > L'9') return -1;
        v = v * 10 + (key[i] - L'0');
        if (v > 1000000) return -1;
    }
    return v;
}

// BackK／BackTitleK／BackSearchK（Forward も同じ）を list に入れる。該当するキーなら true
bool SetEntry(std::vector<Entry>& list, std::wstring_view key, std::wstring_view prefix, std::wstring_view value) {
    if (!IStartsWith(key, prefix)) return false;
    const std::wstring_view rest = key.substr(prefix.size());
    std::wstring Entry::*field = &Entry::title;
    int index = IndexOfKey(rest, L"Title");
    if (index < 0) {
        field = &Entry::search;
        index = IndexOfKey(rest, L"Search");
    }
    if (index < 0) {
        field = &Entry::path;
        index = IndexOfKey(rest, L"");
    }
    if (index < 0) return false;
    if (static_cast<size_t>(index) >= kMaxSavedHistory) return true;  // 保存する件数を超える番号は無視する
    if (list.size() <= static_cast<size_t>(index)) list.resize(static_cast<size_t>(index) + 1);
    list[static_cast<size_t>(index)].*field = value;
    return true;
}

// 新しい順の項目を、History の並び（古い順）の場所の一覧にする。解析名が空の項目は読み飛ばす
std::vector<Location> ToLocations(std::vector<Entry> entries) {
    std::vector<Location> r;
    r.reserve(entries.size());
    for (size_t k = entries.size(); k > 0; --k) {
        Entry& e = entries[k - 1];
        if (e.path.empty()) continue;
        Location l;
        l.title = e.title.empty() ? e.path : std::move(e.title);
        l.parsingName = std::move(e.path);
        l.searchKeyword = std::move(e.search);
        r.push_back(std::move(l));
    }
    return r;
}
}  // namespace

std::wstring SerializeTabHistory(const SessionData& session) {
    std::wstring out;
    out.reserve(4096);
    out += Fmt(L"[%ls]\nVersion=%d\nTabCount=%u\n", kHeader, kTabHistoryVersion, static_cast<unsigned>(session.tabs.size()));
    for (size_t i = 0; i < session.tabs.size(); ++i) {
        const TabSnapshot& t = session.tabs[i];
        out += Fmt(L"\n[Tab%u]\nLocation=", static_cast<unsigned>(i));
        AppendClean(out, t.location.parsingName);
        out += L'\n';
        AppendEntries(out, L"Back", t.back);
        AppendEntries(out, L"Forward", t.forward);
    }
    return out;
}

bool ParseTabHistory(const std::wstring& text, SessionData* session, LoadInfo* info) {
    std::map<int, ParsedTab> tabs;
    bool headerSeen = false;
    int version = -1;
    bool inHeader = false;
    ParsedTab* current = nullptr;
    const std::wstring_view all(text);  // 行ごとに文字列を複製しない（件数が多くても起動が遅くならないように）
    size_t start = 0;
    while (start <= all.size()) {
        size_t end = all.find(L'\n', start);
        if (end == std::wstring_view::npos) end = all.size();
        std::wstring_view line = TrimView(all.substr(start, end - start));
        start = end + 1;
        if (line.empty() || line[0] == L';' || line[0] == L'#') continue;
        if (line.front() == L'[' && line.back() == L']') {
            std::wstring_view name = TrimView(line.substr(1, line.size() - 2));
            current = nullptr;
            inHeader = IEquals(name, kHeader);
            if (inHeader) {
                headerSeen = true;
            } else {
                int index = IndexOfKey(name, L"Tab");
                if (index >= 0) current = &tabs[index];
            }
            continue;
        }
        size_t eq = line.find(L'=');
        if (eq == std::wstring_view::npos) continue;
        std::wstring_view key = TrimView(line.substr(0, eq));
        std::wstring_view value = TrimView(line.substr(eq + 1));
        if (inHeader) {
            if (IEquals(key, L"Version")) version = ToInt(value, -1);
            continue;
        }
        if (!current) continue;
        if (IEquals(key, L"Location")) {
            current->location = value;
            continue;
        }
        if (!SetEntry(current->back, key, L"Back", value)) SetEntry(current->forward, key, L"Forward", value);  // 知らないキーは無視
    }
    if (!headerSeen || version != kTabHistoryVersion) return false;

    // タブとの対応：同じ位置のタブの場所が同じならそのタブ、違えば場所が同じタブ（まだ対応していないもの）
    for (size_t i = 0; i < session->tabs.size(); ++i) {
        TabSnapshot& t = session->tabs[i];
        ParsedTab* match = nullptr;
        auto it = tabs.find(static_cast<int>(i));
        if (it != tabs.end() && !it->second.used && IEquals(it->second.location, t.location.parsingName)) {
            match = &it->second;
        } else {
            for (auto& kv : tabs) {
                if (!kv.second.used && !kv.second.location.empty() && IEquals(kv.second.location, t.location.parsingName)) {
                    match = &kv.second;
                    break;
                }
            }
        }
        if (!match) continue;
        match->used = true;
        t.back = ToLocations(std::move(match->back));
        t.forward = ToLocations(std::move(match->forward));
    }
    int dropped = 0;
    for (const auto& kv : tabs) {
        if (!kv.second.used && (!kv.second.back.empty() || !kv.second.forward.empty())) ++dropped;
    }
    if (dropped > 0) info->warnings.push_back(Fmt(L"対応するタブがない戻る/進む履歴（%d 個のタブ分）を捨てました", dropped));
    return true;
}

LoadInfo LoadTabHistory(const std::wstring& path, SessionData* session) {
    LoadInfo info;
    std::wstring text;
    if (!LoadTextFile(path, &text, &info)) return info;
    if (!ParseTabHistory(text, session, &info)) {
        info.warnings.push_back(Fmt(L"%ls の形式が違うため読み込めません", path.c_str()));
        info.brokenPath = MoveAsBroken(path);
        info.result = LoadResult::Corrupt;
    }
    return info;
}

void ReadTabHistoryEntries(const std::vector<std::pair<std::wstring, std::wstring>>& entries, TabSnapshot* tab) {
    std::vector<Entry> back, forward;
    for (const auto& kv : entries) {
        if (!SetEntry(back, kv.first, L"Back", kv.second)) SetEntry(forward, kv.first, L"Forward", kv.second);
    }
    tab->back = ToLocations(std::move(back));
    tab->forward = ToLocations(std::move(forward));
}

void WriteTabHistoryKeys(IniDocument* doc, const std::wstring& section, const TabSnapshot& tab) {
    auto write = [&](const std::wstring& prefix, const std::vector<Location>& list) {
        size_t n = std::min(list.size(), kMaxSavedHistory);
        for (size_t k = 0; k < n; ++k) {
            const Location& l = list[list.size() - 1 - k];  // 0 が最も新しい
            std::wstring num = std::to_wstring(k);
            doc->Set(section, prefix + num, l.parsingName);
            doc->Set(section, prefix + L"Title" + num, l.title);
            if (!l.searchKeyword.empty()) doc->Set(section, prefix + L"Search" + num, l.searchKeyword);
        }
    };
    write(L"Back", tab.back);
    write(L"Forward", tab.forward);
}

bool SaveTabHistory(const std::wstring& path, const SessionData& session, DWORD* error) {
    return WriteTextFileAtomic(path, SerializeTabHistory(session), std::wstring(), error);
}

}  // namespace le
