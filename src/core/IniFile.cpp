// LightExplorerCore: INI 形式の読み書き（UTF-8）
#include "IniFile.h"
#include "StringUtil.h"

namespace le {

const std::wstring* IniDocument::Section::Value(std::wstring_view key) const {
    for (const auto& kv : entries) {
        if (IEquals(kv.first, key)) return &kv.second;
    }
    return nullptr;
}

void IniDocument::Section::Put(std::wstring_view key, std::wstring_view value) {
    for (auto& kv : entries) {
        if (IEquals(kv.first, key)) {
            kv.second = value;
            return;
        }
    }
    entries.emplace_back(key, value);
}

void IniDocument::Parse(const std::wstring& text) {
    sections_.clear();
    Section* current = nullptr;
    const std::wstring_view all(text);
    size_t start = 0;
    while (start <= all.size()) {
        size_t end = all.find(L'\n', start);
        if (end == std::wstring_view::npos) end = all.size();
        std::wstring_view line = TrimView(all.substr(start, end - start));
        start = end + 1;
        if (line.empty() || line[0] == L';' || line[0] == L'#') continue;
        if (line.front() == L'[' && line.back() == L']') {
            current = FindOrAdd(TrimView(line.substr(1, line.size() - 2)));
            continue;
        }
        size_t eq = line.find(L'=');
        if (eq == std::wstring_view::npos || !current) continue;
        std::wstring_view key = TrimView(line.substr(0, eq));
        if (key.empty()) continue;
        current->Put(key, TrimView(line.substr(eq + 1)));
    }
}

std::wstring IniDocument::Serialize() const {
    size_t size = 0;
    for (const Section& s : sections_) {
        size += s.name.size() + 4;
        for (const auto& kv : s.entries) size += kv.first.size() + kv.second.size() + 2;
    }
    std::wstring out;
    out.reserve(size);
    for (const Section& s : sections_) {
        if (!out.empty()) out += L'\n';
        out.append(1, L'[').append(s.name).append(L"]\n");
        for (const auto& kv : s.entries) out.append(kv.first).append(1, L'=').append(kv.second).append(1, L'\n');
    }
    return out;
}

const IniDocument::Section* IniDocument::Find(std::wstring_view section) const {
    for (const auto& s : sections_) {
        if (IEquals(s.name, section)) return &s;
    }
    return nullptr;
}

IniDocument::Section* IniDocument::FindOrAdd(std::wstring_view section) {
    // 続けて同じセクションに書くことが多いため、最後に加えたセクションから先に見る（同じ名前のセクションは 1 つしかない）
    for (auto it = sections_.rbegin(); it != sections_.rend(); ++it) {
        if (IEquals(it->name, section)) return &*it;
    }
    sections_.push_back(Section{std::wstring(section), {}});
    return &sections_.back();
}

const std::wstring* IniDocument::FindValue(std::wstring_view section, std::wstring_view key) const {
    const Section* s = Find(section);
    return s ? s->Value(key) : nullptr;
}

bool IniDocument::HasSection(std::wstring_view section) const { return Find(section) != nullptr; }

bool IniDocument::Has(std::wstring_view section, std::wstring_view key) const { return FindValue(section, key) != nullptr; }

std::wstring IniDocument::Get(std::wstring_view section, std::wstring_view key, std::wstring_view def) const {
    const std::wstring* v = FindValue(section, key);
    return v ? *v : std::wstring(def);
}

const std::vector<std::pair<std::wstring, std::wstring>>* IniDocument::Entries(std::wstring_view section) const {
    const Section* s = Find(section);
    return s ? &s->entries : nullptr;
}

int IniDocument::GetInt(std::wstring_view section, std::wstring_view key, int def) const {
    const std::wstring* v = FindValue(section, key);
    return v ? ToInt(*v, def) : def;
}

bool IniDocument::GetBool(std::wstring_view section, std::wstring_view key, bool def) const {
    const std::wstring* v = FindValue(section, key);
    if (v && *v == L"1") return true;
    if (v && *v == L"0") return false;
    return def;
}

void IniDocument::Set(std::wstring_view section, std::wstring_view key, std::wstring_view value) {
    Section* s = FindOrAdd(section);
    if (value.find_first_of(L"\r\n") == std::wstring_view::npos) {
        s->Put(key, value);
        return;
    }
    // 値に改行が入ると形式が壊れるため取り除く
    std::wstring v(value);
    v.erase(std::remove_if(v.begin(), v.end(), [](wchar_t c) { return c == L'\r' || c == L'\n'; }), v.end());
    s->Put(key, v);
}

void IniDocument::SetInt(std::wstring_view section, std::wstring_view key, int value) {
    Set(section, key, std::to_wstring(value));
}

void IniDocument::SetBool(std::wstring_view section, std::wstring_view key, bool value) {
    Set(section, key, value ? L"1" : L"0");
}

}  // namespace le
