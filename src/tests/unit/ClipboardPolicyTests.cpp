// UT-46：終了時のクリップボードの判定（ClipboardPolicy。LST-09）
#include "TestCommon.h"
#include "../../core/ClipboardPolicy.h"

using namespace Microsoft::VisualStudio::CppUnitTestFramework;

namespace LightExplorerUnitTests {

namespace {

// LightExplorer が置いたファイルのデータ
le::ClipboardState Files(bool cut) {
    le::ClipboardState s;
    s.ours = true;
    s.hasFiles = true;
    s.cut = cut;
    return s;
}

int Decide(const le::ClipboardState& s) { return static_cast<int>(le::DecideClipboardOnExit(s)); }

const int kNone = static_cast<int>(le::ClipboardExitAction::None);
const int kSaveFiles = static_cast<int>(le::ClipboardExitAction::SaveFiles);
const int kSaveAll = static_cast<int>(le::ClipboardExitAction::SaveAll);
const int kClear = static_cast<int>(le::ClipboardExitAction::Clear);

}  // namespace

TEST_CLASS(ClipboardPolicyTests) {
public:
    TEST_METHOD(UT46_ClipboardOnExit) {
        // コピー：ファイルの情報を書き出す（貼り付けの実行中・貼り付け済みでも、もう一度貼り付けられるように書き出す）
        LE_ASSERT_INT(kSaveFiles, Decide(Files(false)));
        le::ClipboardState s = Files(false);
        s.inOperation = true;
        LE_ASSERT_INT(kSaveFiles, Decide(s));
        s = Files(false);
        s.moved = true;  // コピーでは「移動が済んだ」は使わない
        LE_ASSERT_INT(kSaveFiles, Decide(s));
        s = Files(false);
        s.wrapped = true;
        LE_ASSERT_INT(kSaveFiles, Decide(s));

        // 切り取り：まだ貼り付けていなければ書き出す。移動が済んだ・実行中なら空にする
        LE_ASSERT_INT(kSaveFiles, Decide(Files(true)));
        s = Files(true);
        s.wrapped = true;
        LE_ASSERT_INT(kSaveFiles, Decide(s));
        s.moved = true;
        LE_ASSERT_INT(kClear, Decide(s));
        s.moved = false;
        s.inOperation = true;
        LE_ASSERT_INT(kClear, Decide(s));
        s = Files(true);
        s.moved = true;
        LE_ASSERT_INT(kClear, Decide(s));

        // 包んで置き直したデータで、ファイルの場所を含まないもの：そのまま書き出す
        s = le::ClipboardState();
        s.ours = true;
        s.wrapped = true;
        LE_ASSERT_INT(kSaveAll, Decide(s));

        // LightExplorer でコピーした文字列（アドレスバーなど）：何もしない
        s = le::ClipboardState();
        s.ours = true;
        LE_ASSERT_INT(kNone, Decide(s));

        // ほかのアプリが置いたままのデータ：ほかの状態に関わらず、何もしない
        for (int bits = 0; bits < 16; ++bits) {
            s = le::ClipboardState();
            s.hasFiles = (bits & 1) != 0;
            s.cut = (bits & 2) != 0;
            s.moved = (bits & 4) != 0;
            s.inOperation = (bits & 8) != 0;
            LE_ASSERT_INT(kNone, Decide(s));
        }
    }
};

}  // namespace LightExplorerUnitTests
