// LightExplorerCore: Windows のエクスプローラーの表示の設定が変わったかの判定（LST-05。設計書 4.22）
#include "ExplorerSettings.h"

namespace le {

namespace {
// ファイル一覧の見え方が変わる設定（「エクスプローラーのオプション」の「表示」タブの項目）
const wchar_t* const kNames[] = {
    L"HideFileExt",                // 登録されている拡張子は表示しない
    L"Hidden",                     // 隠しファイル、隠しフォルダー、および隠しドライブを表示する
    L"ShowSuperHidden",            // 保護されたオペレーティング システム ファイルを表示しない
    L"HideDrivesWithNoMedia",      // 空のドライブを表示しない
    L"IconsOnly",                  // 常にアイコンを表示し、縮小版は表示しない
    L"ShowTypeOverlay",            // 縮小版にファイル アイコンを表示する
    L"ShowCompColor",              // 暗号化や圧縮された NTFS ファイルをカラーで表示する
    L"ShowEncryptCompressedColor",  // 同上（Windows の版によって名前が違う）
    L"AutoCheckSelect",            // チェック ボックスを使用して項目を選択する
    L"UseCompactMode",             // 項目間のスペースを減らす (コンパクト ビュー)
};
}  // namespace

ExplorerSettingsWatcher::ExplorerSettingsWatcher(Reader reader) : reader_(std::move(reader)), last_(Read()) {}

std::vector<int64_t> ExplorerSettingsWatcher::Read() const {
    std::vector<int64_t> values;
    for (const wchar_t* name : kNames) {
        DWORD v = 0;
        values.push_back(reader_ && reader_(name, &v) ? static_cast<int64_t>(v) : -1);
    }
    return values;
}

bool ExplorerSettingsWatcher::CheckChanged() {
    std::vector<int64_t> now = Read();
    if (now == last_) return false;
    last_ = std::move(now);
    return true;
}

bool ReadExplorerSetting(const wchar_t* name, DWORD* value) {
    DWORD cb = sizeof(*value);
    return RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Advanced", name,
                        RRF_RT_REG_DWORD, nullptr, value, &cb) == ERROR_SUCCESS;
}

}  // namespace le
