// LightExplorerCore: 設定（settings.ini）とタブ情報（session.ini）
#include "Settings.h"
#include "IniFile.h"
#include "StringUtil.h"

namespace le {

namespace {
const wchar_t kGeneral[] = L"General";
const wchar_t kFavorites[] = L"Favorites";
const wchar_t kSession[] = L"Session";
const wchar_t kWindow[] = L"Window";
const int kSettingsVersion = 1;
const int kSessionVersion = 1;

// INI 形式のファイルを読む。読めないときは false（info->result に理由）
bool ReadIni(const std::wstring& path, IniDocument* doc, LoadInfo* info) {
    std::wstring text;
    if (!LoadTextFile(path, &text, info)) return false;
    doc->Parse(text);
    return true;
}
}  // namespace

bool LoadTextFile(const std::wstring& path, std::wstring* text, LoadInfo* info, bool moveBroken) {
    DWORD err = 0;
    ReadResult r = ReadTextFile(path, text, &err);
    if (r == ReadResult::Ok) {
        info->result = LoadResult::Ok;
        return true;
    }
    if (r == ReadResult::NotFound) {
        info->result = LoadResult::NotFound;
        return false;
    }
    info->warnings.push_back(Fmt(L"%ls を読み込めません（エラー %lu）", path.c_str(), err));
    if (r == ReadResult::InvalidEncoding && moveBroken) info->brokenPath = MoveAsBroken(path);
    info->result = LoadResult::Corrupt;
    return false;
}

// ---- 設定 ----
bool ParseColorText(const std::wstring& text, int* rgb) {
    std::wstring t = Trim(text);
    if (t.empty()) {
        *rgb = -1;
        return true;
    }
    if (t[0] == L'#') t.erase(0, 1);
    if (t.size() != 6) return false;
    int v = 0;
    for (wchar_t c : t) {
        int d = (c >= L'0' && c <= L'9') ? c - L'0'
                : (c >= L'a' && c <= L'f') ? c - L'a' + 10
                : (c >= L'A' && c <= L'F') ? c - L'A' + 10
                                           : -1;
        if (d < 0) return false;
        v = v * 16 + d;
    }
    *rgb = v;
    return true;
}

std::wstring FormatColorText(int rgb) { return rgb < 0 ? std::wstring() : Fmt(L"%06X", static_cast<unsigned>(rgb & 0xFFFFFF)); }

LoadInfo LoadSettings(const std::wstring& path, Settings* s) {
    LoadInfo info;
    *s = Settings();
    IniDocument doc;
    if (!ReadIni(path, &doc, &info)) return info;
    if (!ReadSettingsDoc(doc, s, &info)) {
        info.brokenPath = MoveAsBroken(path);
        info.result = LoadResult::Corrupt;
    }
    return info;
}

bool ReadSettingsDoc(const IniDocument& doc, Settings* s, LoadInfo* infoOut) {
    LoadInfo& info = *infoOut;
    *s = Settings();
    int version = doc.GetInt(kGeneral, L"Version", kSettingsVersion);
    if (version != kSettingsVersion) {
        info.warnings.push_back(Fmt(L"設定ファイルの版数 %d は読み込めません", version));
        return false;
    }
    // 0／1 以外の値は既定値にし、警告を残す
    auto readBool = [&](const wchar_t* key, bool def) {
        if (!doc.Has(kGeneral, key)) return def;
        std::wstring v = doc.Get(kGeneral, key);
        if (v == L"1") return true;
        if (v == L"0") return false;
        info.warnings.push_back(Fmt(L"%ls=%ls は不正な値のため既定値にしました", key, v.c_str()));
        return def;
    };
    // 整数の設定：範囲外・数値でない値は既定値にし、警告を残す
    auto readInt = [&](const wchar_t* key, int def, int min, int max) {
        if (!doc.Has(kGeneral, key)) return def;
        std::wstring text = doc.Get(kGeneral, key);
        int v = ToInt(text, min - 1);  // 数値でないときは範囲外として扱う
        if (v < min || v > max) {
            info.warnings.push_back(Fmt(L"%ls=%ls は範囲外または不正な値のため %d にしました", key, text.c_str(), def));
            return def;
        }
        return v;
    };
    // 色の設定（RRGGBB）：不正な値は既定の色（-1）にし、警告を残す
    auto readColor = [&](const wchar_t* key) {
        int rgb = -1;
        std::wstring text = doc.Get(kGeneral, key);
        if (!ParseColorText(text, &rgb)) {
            info.warnings.push_back(Fmt(L"%ls=%ls は不正な値のため、既定の色にしました", key, text.c_str()));
            return -1;
        }
        return rgb;
    };
    s->showUpButton = readBool(L"ShowUpButton", true);
    std::wstring nt = doc.Get(kGeneral, L"NewTabFolder", L"Current");
    if (IEquals(nt, L"PC")) {
        s->newTabFolder = NewTabFolder::PC;
    } else if (IEquals(nt, L"Custom")) {
        s->newTabFolder = NewTabFolder::Custom;
    } else {
        if (!IEquals(nt, L"Current")) info.warnings.push_back(L"NewTabFolder の値が不正なため Current にしました");
        s->newTabFolder = NewTabFolder::Current;
    }
    s->newTabCustomPath = doc.Get(kGeneral, L"NewTabCustomPath");
    if (s->newTabFolder == NewTabFolder::Custom && s->newTabCustomPath.empty()) {
        info.warnings.push_back(L"NewTabCustomPath が空のため NewTabFolder を Current にしました");
        s->newTabFolder = NewTabFolder::Current;
    }
    s->viewCacheCount = readInt(L"ViewCacheCount", Settings::kDefaultCache, Settings::kMinCache, Settings::kMaxCache);
    s->sidePanelVisible = readBool(L"SidePanelVisible", true);
    s->previewPaneVisible = readBool(L"PreviewPaneVisible", false);
    s->detailsPaneVisible = readBool(L"DetailsPaneVisible", false);
    s->statusBarVisible = readBool(L"StatusBarVisible", true);
    s->restartNoticeGdi = readInt(L"RestartNoticeGdi", Settings::kDefaultRestartNoticeGdi, 0, Settings::kMaxRestartNoticeGdi);
    s->restartNoticeMemoryMB =
        readInt(L"RestartNoticeMemoryMB", Settings::kDefaultRestartNoticeMemoryMB, 0, Settings::kMaxRestartNoticeMemoryMB);
    s->tabLineColor = readColor(L"TabLineColor");  // VIEW-06
    // タブの表示方法（TAB-08）：MultiRow／SingleRow。それ以外は MultiRow にし、警告を残す
    if (doc.Has(kGeneral, L"TabLayout")) {
        std::wstring layout = doc.Get(kGeneral, L"TabLayout");
        if (IEquals(layout, L"SingleRow")) {
            s->tabLayout = TabLayout::SingleRow;
        } else {
            if (!IEquals(layout, L"MultiRow")) {
                info.warnings.push_back(Fmt(L"TabLayout=%ls は不正な値のため MultiRow にしました", layout.c_str()));
            }
            s->tabLayout = TabLayout::MultiRow;
        }
    }
    s->tabCloseAlways = readBool(L"TabCloseAlways", true);  // TAB-02
    s->lockIconColor = readColor(L"LockIconColor");         // VIEW-07
    s->resourceCheckSeconds = readInt(L"ResourceCheckSeconds", Settings::kDefaultResourceCheckSeconds,
                                      Settings::kMinResourceCheckSeconds, Settings::kMaxResourceCheckSeconds);
    // 接続の確認の間隔：0（確認しない）、または 5〜3600 秒
    s->connectionCheckSeconds = readInt(L"ConnectionCheckSeconds", Settings::kDefaultConnectionCheckSeconds, 0,
                                        Settings::kMaxConnectionCheckSeconds);
    if (s->connectionCheckSeconds > 0 && s->connectionCheckSeconds < Settings::kMinConnectionCheckSeconds) {
        info.warnings.push_back(Fmt(L"ConnectionCheckSeconds=%d は範囲外のため %d にしました", s->connectionCheckSeconds,
                                    Settings::kDefaultConnectionCheckSeconds));
        s->connectionCheckSeconds = Settings::kDefaultConnectionCheckSeconds;
    }
    s->addressHistoryDropdown = readBool(L"AddressHistoryDropdown", true);  // NAV-09
    int favCount = std::max(0, std::min(static_cast<int>(Settings::kMaxFavorites), doc.GetInt(kFavorites, L"Count", 0)));
    for (int i = 0; i < favCount; ++i) {
        std::wstring item = doc.Get(kFavorites, Fmt(L"Item%d", i));
        if (!item.empty()) s->favorites.push_back(item);
    }
    return true;
}

bool SaveSettings(const std::wstring& path, const Settings& s, DWORD* error) {
    IniDocument doc;
    WriteSettingsDoc(&doc, s);
    return WriteTextFileAtomic(path, doc.Serialize(), std::wstring(), error);
}

void WriteSettingsDoc(IniDocument* docOut, const Settings& s) {
    IniDocument& doc = *docOut;
    doc.SetInt(kGeneral, L"Version", kSettingsVersion);
    doc.SetBool(kGeneral, L"ShowUpButton", s.showUpButton);
    doc.Set(kGeneral, L"NewTabFolder",
            s.newTabFolder == NewTabFolder::PC ? L"PC" : s.newTabFolder == NewTabFolder::Custom ? L"Custom" : L"Current");
    doc.Set(kGeneral, L"NewTabCustomPath", s.newTabCustomPath);
    doc.SetInt(kGeneral, L"ViewCacheCount", s.viewCacheCount);
    doc.SetBool(kGeneral, L"SidePanelVisible", s.sidePanelVisible);
    doc.SetBool(kGeneral, L"PreviewPaneVisible", s.previewPaneVisible);
    doc.SetBool(kGeneral, L"DetailsPaneVisible", s.detailsPaneVisible);
    doc.SetBool(kGeneral, L"StatusBarVisible", s.statusBarVisible);
    doc.SetInt(kGeneral, L"RestartNoticeGdi", s.restartNoticeGdi);
    doc.SetInt(kGeneral, L"RestartNoticeMemoryMB", s.restartNoticeMemoryMB);
    doc.SetInt(kGeneral, L"ResourceCheckSeconds", s.resourceCheckSeconds);
    doc.Set(kGeneral, L"TabLineColor", FormatColorText(s.tabLineColor));
    doc.Set(kGeneral, L"TabLayout", s.tabLayout == TabLayout::SingleRow ? L"SingleRow" : L"MultiRow");
    doc.SetBool(kGeneral, L"TabCloseAlways", s.tabCloseAlways);
    doc.Set(kGeneral, L"LockIconColor", FormatColorText(s.lockIconColor));
    doc.SetInt(kGeneral, L"ConnectionCheckSeconds", s.connectionCheckSeconds);
    doc.SetBool(kGeneral, L"AddressHistoryDropdown", s.addressHistoryDropdown);
    size_t favCount = std::min(s.favorites.size(), Settings::kMaxFavorites);
    doc.SetInt(kFavorites, L"Count", static_cast<int>(favCount));
    for (size_t i = 0; i < favCount; ++i) doc.Set(kFavorites, Fmt(L"Item%u", static_cast<unsigned>(i)), s.favorites[i]);
}

// ---- タブ情報 ----
bool ReadWindowDoc(const IniDocument& doc, WindowRect* w) {
    *w = WindowRect();
    if (!doc.HasSection(kWindow)) return false;
    w->left = doc.GetInt(kWindow, L"Left", 0);
    w->top = doc.GetInt(kWindow, L"Top", 0);
    w->right = doc.GetInt(kWindow, L"Right", 0);
    w->bottom = doc.GetInt(kWindow, L"Bottom", 0);
    w->maximized = doc.GetBool(kWindow, L"Maximized", false);
    w->valid = (w->right - w->left) >= 200 && (w->bottom - w->top) >= 150;
    return true;
}

void WriteWindowDoc(IniDocument* doc, const WindowRect& w) {
    doc->SetInt(kWindow, L"Left", w.left);
    doc->SetInt(kWindow, L"Top", w.top);
    doc->SetInt(kWindow, L"Right", w.right);
    doc->SetInt(kWindow, L"Bottom", w.bottom);
    doc->SetBool(kWindow, L"Maximized", w.maximized);
}

bool ReadSessionDoc(const IniDocument& doc, SessionData* s, LoadInfo* info) {
    *s = SessionData();
    if (!doc.HasSection(kSession) || doc.GetInt(kSession, L"Version", -1) != kSessionVersion) return false;
    int count = doc.GetInt(kSession, L"TabCount", 0);
    if (count < 0 || count > 10000) return false;
    int active = doc.GetInt(kSession, L"ActiveIndex", 0);
    int activeAfter = 0;
    for (int i = 0; i < count; ++i) {
        std::wstring sec = Fmt(L"Tab%d", i);
        TabSnapshot t;
        t.location.parsingName = doc.Get(sec, L"Location");
        t.location.title = doc.Get(sec, L"Title");
        t.locked = doc.GetBool(sec, L"Locked", false);
        if (t.location.parsingName.empty()) {
            info->warnings.push_back(Fmt(L"タブ %d の場所が空のため読み飛ばしました", i));
            continue;
        }
        if (t.location.title.empty()) t.location.title = t.location.parsingName;
        if (i == active) activeAfter = static_cast<int>(s->tabs.size());
        s->tabs.push_back(std::move(t));
    }
    s->activeIndex = (active >= 0 && active < count && !s->tabs.empty()) ? activeAfter : 0;
    ReadWindowDoc(doc, &s->window);
    return true;
}

LoadInfo LoadSession(const std::wstring& path, SessionData* s) {
    LoadInfo info;
    *s = SessionData();
    IniDocument doc;
    if (ReadIni(path, &doc, &info) && ReadSessionDoc(doc, s, &info)) return info;
    const bool notFound = info.result == LoadResult::NotFound;
    if (!notFound && info.brokenPath.empty() && FileExists(path)) info.brokenPath = MoveAsBroken(path);
    // 1 世代前のファイルを試す
    IniDocument bak;
    LoadInfo bakInfo;
    if (ReadIni(SessionBackupPath(path), &bak, &bakInfo) && ReadSessionDoc(bak, s, &info)) {
        info.result = notFound ? LoadResult::Ok : LoadResult::Recovered;
        return info;
    }
    *s = SessionData();
    info.result = notFound ? LoadResult::NotFound : LoadResult::Corrupt;
    return info;
}

std::wstring SerializeSession(const SessionData& s) {
    IniDocument doc;
    WriteSessionDoc(&doc, s);
    return doc.Serialize();
}

bool SaveSession(const std::wstring& path, const SessionData& s, DWORD* error) {
    return WriteTextFileAtomic(path, SerializeSession(s), SessionBackupPath(path), error);
}

void WriteSessionDoc(IniDocument* docOut, const SessionData& s) {
    IniDocument& doc = *docOut;
    doc.SetInt(kSession, L"Version", kSessionVersion);
    doc.SetInt(kSession, L"TabCount", static_cast<int>(s.tabs.size()));
    doc.SetInt(kSession, L"ActiveIndex", s.activeIndex);
    if (s.window.valid) WriteWindowDoc(&doc, s.window);
    for (size_t i = 0; i < s.tabs.size(); ++i) {
        std::wstring sec = Fmt(L"Tab%u", static_cast<unsigned>(i));
        doc.Set(sec, L"Location", s.tabs[i].location.parsingName);
        doc.Set(sec, L"Title", s.tabs[i].location.title);
        doc.SetBool(sec, L"Locked", s.tabs[i].locked);
    }
}

// ---- 入力の正規化 ----
std::wstring NormalizeAddressInput(const std::wstring& input) {
    std::wstring s = Trim(input);
    if (s.size() >= 2 && s.front() == L'"' && s.back() == L'"') s = Trim(s.substr(1, s.size() - 2));
    s = ExpandEnv(s);
    if (s.size() == 2 && iswalpha(s[0]) && s[1] == L':') s += L'\\';
    return s;
}

bool IsUncPath(const std::wstring& path) {
    return path.size() >= 3 && path[0] == L'\\' && path[1] == L'\\' && path[2] != L'?' && path[2] != L'.';
}

}  // namespace le
