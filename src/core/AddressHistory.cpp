// LightExplorerCore: アドレスバーの履歴（NAV-09。設計書 4.17）
#include "AddressHistory.h"
#include "IniFile.h"
#include "StringUtil.h"

namespace le {

namespace {
const wchar_t kSection[] = L"AddressHistory";
const int kHistoryVersion = 1;
}  // namespace

bool AddressHistory::Records(NavKind kind) {
    return kind == NavKind::Normal || kind == NavKind::Up || kind == NavKind::Back || kind == NavKind::Forward;
}

bool AddressHistory::Add(const Location& loc) {
    if (loc.Empty() || loc.IsSearch()) return false;
    Location item;
    item.parsingName = loc.parsingName;
    item.title = loc.title.empty() ? loc.parsingName : loc.title;
    for (size_t i = 0; i < items_.size(); ++i) {
        if (!IEquals(items_[i].parsingName, item.parsingName)) continue;
        if (i == 0 && items_[0].parsingName == item.parsingName && items_[0].title == item.title) return false;
        items_.erase(items_.begin() + static_cast<std::ptrdiff_t>(i));
        break;
    }
    items_.insert(items_.begin(), item);
    if (items_.size() > kMax) items_.resize(kMax);
    dirty_ = true;
    return true;
}

std::vector<size_t> AddressHistory::Filter(const std::wstring& text) const {
    std::vector<size_t> r;
    std::wstring key = ToLower(Trim(text));
    for (size_t i = 0; i < items_.size(); ++i) {
        if (key.empty() || ToLower(items_[i].parsingName).find(key) != std::wstring::npos ||
            ToLower(items_[i].title).find(key) != std::wstring::npos) {
            r.push_back(i);
        }
    }
    return r;
}

void AddressHistory::Clear() {
    if (!items_.empty()) dirty_ = true;
    items_.clear();
}

LoadInfo LoadAddressHistory(const std::wstring& path, AddressHistory* history) {
    LoadInfo info;
    *history = AddressHistory();
    std::wstring text;
    if (!LoadTextFile(path, &text, &info)) return info;
    IniDocument doc;
    doc.Parse(text);
    if (!ReadAddressHistoryDoc(doc, history, &info)) {
        info.warnings.push_back(Fmt(L"%ls の形式が違うため読み込めません", path.c_str()));
        info.brokenPath = MoveAsBroken(path);
        info.result = LoadResult::Corrupt;
    }
    return info;
}

bool ReadAddressHistoryDoc(const IniDocument& doc, AddressHistory* history, LoadInfo* info) {
    *history = AddressHistory();
    if (!doc.HasSection(kSection) || doc.GetInt(kSection, L"Version", -1) != kHistoryVersion) return false;
    int count = doc.GetInt(kSection, L"Count", 0);
    if (count < 0 || count > static_cast<int>(AddressHistory::kMax)) {
        info->warnings.push_back(Fmt(L"Count=%d は範囲外のため 0〜%u に収めました", count,
                                     static_cast<unsigned>(AddressHistory::kMax)));
        count = std::max(0, std::min(count, static_cast<int>(AddressHistory::kMax)));
    }
    // 古いものから先頭に入れていく（同じ場所が重なっていたら、新しいほうが残る）
    for (int i = count - 1; i >= 0; --i) {
        Location loc;
        loc.parsingName = doc.Get(kSection, Fmt(L"Item%d", i));
        loc.title = doc.Get(kSection, Fmt(L"Title%d", i));
        if (loc.parsingName.empty()) continue;
        history->Add(loc);
    }
    history->ClearDirty();
    return true;
}

void WriteAddressHistoryDoc(IniDocument* doc, const AddressHistory& history) {
    const std::vector<Location>& items = history.Items();
    doc->SetInt(kSection, L"Version", kHistoryVersion);
    doc->SetInt(kSection, L"Count", static_cast<int>(items.size()));
    for (size_t i = 0; i < items.size(); ++i) {
        doc->Set(kSection, Fmt(L"Item%u", static_cast<unsigned>(i)), items[i].parsingName);
        doc->Set(kSection, Fmt(L"Title%u", static_cast<unsigned>(i)), items[i].title);
    }
}

std::wstring SerializeAddressHistory(const AddressHistory& history) {
    IniDocument doc;
    WriteAddressHistoryDoc(&doc, history);
    return doc.Serialize();
}

bool SaveAddressHistory(const std::wstring& path, const AddressHistory& history, DWORD* error) {
    return WriteTextFileAtomic(path, SerializeAddressHistory(history), std::wstring(), error);
}

}  // namespace le
