// LightExplorerCore: 設定の移行（エクスポート／インポート。ETC-08。設計書 4.19・5.9）
#include "SettingsTransfer.h"
#include "IniFile.h"
#include "StringUtil.h"
#include "TabHistory.h"

namespace le {

namespace {
const wchar_t kExport[] = L"Export";
const int kExportVersion = 1;

struct ItemName {
    unsigned item;
    const wchar_t* name;
};
const ItemName kItemNames[] = {
    {kTransferSettings, L"Settings"},
    {kTransferTabs, L"Tabs"},
    {kTransferTabHistory, L"TabHistory"},
    {kTransferAddressHistory, L"AddressHistory"},
    {kTransferWindow, L"Window"},
};

std::wstring ContentsText(unsigned items) {
    std::wstring r;
    for (const ItemName& n : kItemNames) {
        if (items & n.item) r += (r.empty() ? L"" : L",") + std::wstring(n.name);
    }
    return r;
}

unsigned ParseContents(const std::wstring& text) {
    unsigned items = 0;
    size_t start = 0;
    while (start <= text.size()) {
        size_t end = text.find(L',', start);
        if (end == std::wstring::npos) end = text.size();
        std::wstring name = Trim(text.substr(start, end - start));
        start = end + 1;
        for (const ItemName& n : kItemNames) {
            if (IEquals(name, n.name)) items |= n.item;  // 知らない名前は無視する
        }
    }
    return items;
}
}  // namespace

unsigned NormalizeTransferItems(unsigned items) {
    items &= kTransferAll;
    if (!(items & kTransferTabs)) items &= ~static_cast<unsigned>(kTransferTabHistory);
    return items;
}

std::wstring NowText() {
    SYSTEMTIME st;
    GetLocalTime(&st);
    return Fmt(L"%04u-%02u-%02u %02u:%02u:%02u", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
}

std::wstring SerializeTransfer(const TransferData& data, unsigned itemsIn) {
    unsigned items = NormalizeTransferItems(itemsIn);
    if (!data.session.window.valid) items &= ~static_cast<unsigned>(kTransferWindow);  // 位置が分からなければ書かない
    IniDocument doc;
    doc.SetInt(kExport, L"Version", kExportVersion);
    doc.Set(kExport, L"Application", L"LightExplorer");
    doc.Set(kExport, L"AppVersion", data.appVersion);
    doc.Set(kExport, L"ExportedAt", data.exportedAt);
    doc.Set(kExport, L"Contents", ContentsText(items));
    if (items & kTransferSettings) WriteSettingsDoc(&doc, data.settings);
    if (items & kTransferTabs) {
        SessionData s = data.session;
        if (!(items & kTransferWindow)) s.window.valid = false;
        WriteSessionDoc(&doc, s);
        if (items & kTransferTabHistory) {
            for (size_t i = 0; i < s.tabs.size(); ++i) WriteTabHistoryKeys(&doc, Fmt(L"Tab%u", static_cast<unsigned>(i)), s.tabs[i]);
        }
    } else if (items & kTransferWindow) {
        WriteWindowDoc(&doc, data.session.window);
    }
    if (items & kTransferAddressHistory) WriteAddressHistoryDoc(&doc, data.addressHistory);
    return L"; LightExplorer の設定とタブのエクスポート（メモ帳などで直せます）\n" + doc.Serialize();
}

bool ParseTransfer(const std::wstring& text, TransferData* data, LoadInfo* info) {
    *data = TransferData();
    IniDocument doc;
    doc.Parse(text);
    if (!doc.HasSection(kExport) || doc.GetInt(kExport, L"Version", -1) != kExportVersion) return false;
    data->appVersion = doc.Get(kExport, L"AppVersion");
    data->exportedAt = doc.Get(kExport, L"ExportedAt");
    unsigned contents = NormalizeTransferItems(ParseContents(doc.Get(kExport, L"Contents")));
    if (contents & kTransferSettings) {
        if (!ReadSettingsDoc(doc, &data->settings, info)) return false;
    }
    if (contents & kTransferTabs) {
        if (!ReadSessionDoc(doc, &data->session, info)) return false;
        if (contents & kTransferTabHistory) {
            // 場所が空のタブは読み飛ばされるため（ReadSessionDoc）、同じ規則で [TabN] とタブを対応させる
            int count = doc.GetInt(L"Session", L"TabCount", 0);
            size_t k = 0;
            for (int i = 0; i < count && k < data->session.tabs.size(); ++i) {
                std::wstring sec = Fmt(L"Tab%d", i);
                if (doc.Get(sec, L"Location").empty()) continue;
                if (const auto* entries = doc.Entries(sec)) ReadTabHistoryEntries(*entries, &data->session.tabs[k]);
                ++k;
            }
        }
        if (!(contents & kTransferWindow)) data->session.window = WindowRect();
    } else if (contents & kTransferWindow) {
        ReadWindowDoc(doc, &data->session.window);
    }
    if ((contents & kTransferWindow) && !data->session.window.valid) {
        info->warnings.push_back(L"ウィンドウの位置・大きさが正しくないため、読み込みません");
        contents &= ~static_cast<unsigned>(kTransferWindow);
    }
    if (contents & kTransferAddressHistory) {
        if (!ReadAddressHistoryDoc(doc, &data->addressHistory, info)) return false;
    }
    data->contents = contents;
    return true;
}

LoadInfo LoadTransfer(const std::wstring& path, TransferData* data) {
    LoadInfo info;
    *data = TransferData();
    std::wstring text;
    if (!LoadTextFile(path, &text, &info, false)) return info;  // 利用者のファイルなので、別名で退避しない
    if (!ParseTransfer(text, data, &info)) {
        info.warnings.push_back(Fmt(L"%ls は LightExplorer のエクスポートのファイルではないか、形式が違います", path.c_str()));
        *data = TransferData();
        info.result = LoadResult::Corrupt;
    }
    return info;
}

bool SaveTransfer(const std::wstring& path, const TransferData& data, unsigned items, DWORD* error) {
    return WriteTextFileAtomic(path, SerializeTransfer(data, items), std::wstring(), error);
}

TransferData BuildImportResult(const TransferData& current, const TransferData& file, unsigned items, bool append) {
    TransferData r = current;
    r.contents = kTransferAll;
    unsigned use = NormalizeTransferItems(items & file.contents);
    if (use & kTransferSettings) r.settings = file.settings;
    if (use & kTransferTabs) {
        std::vector<TabSnapshot> tabs = file.session.tabs;
        if (!(use & kTransferTabHistory)) {
            for (auto& t : tabs) {
                t.back.clear();
                t.forward.clear();
            }
        }
        if (append) {
            // 今のタブの後ろに追加する。選択中のタブは今のまま
            r.session.tabs.insert(r.session.tabs.end(), tabs.begin(), tabs.end());
        } else {
            r.session.tabs = tabs;
            int active = file.session.activeIndex;
            r.session.activeIndex = (active >= 0 && static_cast<size_t>(active) < tabs.size()) ? active : 0;
        }
    }
    if (use & kTransferWindow) r.session.window = file.session.window;
    if (use & kTransferAddressHistory) {
        if (append) {
            // 今の履歴の後ろに、ファイルの履歴のうち今の履歴にない場所を並べる（最大 kMax 件）
            std::vector<Location> list = current.addressHistory.Items();  // 新しい順
            for (const auto& l : file.addressHistory.Items()) {
                if (list.size() >= AddressHistory::kMax) break;
                bool found = false;
                for (const auto& e : list) {
                    if (IEquals(e.parsingName, l.parsingName)) {
                        found = true;
                        break;
                    }
                }
                if (!found) list.push_back(l);
            }
            AddressHistory merged;
            for (size_t i = list.size(); i > 0; --i) merged.Add(list[i - 1]);
            r.addressHistory = merged;
        } else {
            r.addressHistory = file.addressHistory;
        }
    }
    return r;
}

}  // namespace le
