// UT-47：Windows のエクスプローラーの表示の設定が変わったかの判定（ExplorerSettingsWatcher。LST-05）
#include "TestCommon.h"
#include "../../core/ExplorerSettings.h"

#include <map>

using namespace Microsoft::VisualStudio::CppUnitTestFramework;

namespace LightExplorerUnitTests {

TEST_CLASS(ExplorerSettingsTests) {
public:
    TEST_METHOD(UT47_ExplorerSettingsChanged) {
        // Windows の設定の代わり（テストでは、実際の設定は読み書きしない）
        std::map<std::wstring, DWORD> values = {{L"HideFileExt", 1}, {L"Hidden", 2}};
        le::ExplorerSettingsWatcher w([&](const wchar_t* name, DWORD* value) {
            auto it = values.find(name);
            if (it == values.end()) return false;
            *value = it->second;
            return true;
        });

        // 変わっていなければ、何度確かめても false
        LE_ASSERT_FALSE(w.CheckChanged());
        LE_ASSERT_FALSE(w.CheckChanged());

        // 変わったら 1 回だけ true。元に戻したときも true
        values[L"HideFileExt"] = 0;
        LE_ASSERT_TRUE(w.CheckChanged());
        LE_ASSERT_FALSE(w.CheckChanged());
        values[L"HideFileExt"] = 1;
        LE_ASSERT_TRUE(w.CheckChanged());
        LE_ASSERT_FALSE(w.CheckChanged());

        // 続けて 2 つ変わっても、確かめたときに 1 回だけ true
        values[L"HideFileExt"] = 0;
        values[L"Hidden"] = 1;
        LE_ASSERT_TRUE(w.CheckChanged());
        LE_ASSERT_FALSE(w.CheckChanged());

        // なかった値ができた（0 でも）、あった値がなくなった
        values[L"ShowSuperHidden"] = 0;
        LE_ASSERT_TRUE(w.CheckChanged());
        LE_ASSERT_FALSE(w.CheckChanged());
        values.erase(L"ShowSuperHidden");
        LE_ASSERT_TRUE(w.CheckChanged());
        LE_ASSERT_FALSE(w.CheckChanged());

        // ファイル一覧に関係しない設定（タスク バーなど）は見ない
        values[L"TaskbarAl"] = 1;
        LE_ASSERT_FALSE(w.CheckChanged());
    }
};

}  // namespace LightExplorerUnitTests
