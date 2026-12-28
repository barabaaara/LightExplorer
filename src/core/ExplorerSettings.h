// LightExplorerCore: Windows のエクスプローラーの表示の設定（拡張子、隠しファイルなど）が変わったかの判定
// （LST-05。設計書 4.22）
#pragma once
#include "CoreCommon.h"

namespace le {

class ExplorerSettingsWatcher {
public:
    // name の値を読む。値がなければ false
    using Reader = std::function<bool(const wchar_t* name, DWORD* value)>;

    // 作った時点の値を覚える
    explicit ExplorerSettingsWatcher(Reader reader);
    // 前回（最初は作った時点）から変わっていれば true。今の値を覚え直す
    bool CheckChanged();

private:
    std::vector<int64_t> Read() const;

    Reader reader_;
    std::vector<int64_t> last_;  // 値がないものは -1
};

// Windows のエクスプローラーの設定（HKEY_CURRENT_USER の Explorer\Advanced）を読む。書き込みはしない
bool ReadExplorerSetting(const wchar_t* name, DWORD* value);

}  // namespace le
