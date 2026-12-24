// UT-25・26：表示部品（ファイル一覧）の割り当て（ViewPoolPolicy）
#include "TestCommon.h"
#include "../../core/ViewPoolPolicy.h"

using namespace Microsoft::VisualStudio::CppUnitTestFramework;

namespace LightExplorerUnitTests {

namespace {

using Kind = le::PoolDecision::Kind;

le::PoolSlot Slot(uint32_t tabId, uint64_t lastUsed) {
    le::PoolSlot s;
    s.tabId = tabId;
    s.lastUsed = lastUsed;
    return s;
}

// 破棄対象の並びを「1,2,4」の形にする
std::wstring Join(const std::vector<int>& v) {
    std::wstring s;
    for (int i : v) {
        if (!s.empty()) s += L",";
        s += le::Fmt(L"%d", i);
    }
    return s;
}

}  // namespace

TEST_CLASS(ViewPoolPolicyTests) {
public:
    // UT-25：割り当て済み・空きあり・上限未満・上限
    TEST_METHOD(UT25_DecideHost) {
        // 割り当て済み：そのまま使う
        std::vector<le::PoolSlot> slots = {Slot(1, 5), Slot(0, 1), Slot(2, 3)};
        le::PoolDecision d = le::DecideHost(slots, 10, 2, 1);
        LE_ASSERT_INT(Kind::UseExisting, d.kind);
        LE_ASSERT_INT(2, d.slot);

        // 空きあり：空きを使う（新しく作るより先）
        d = le::DecideHost(slots, 10, 3, 1);
        LE_ASSERT_INT(Kind::Reuse, d.kind);
        LE_ASSERT_INT(1, d.slot);

        // 上限未満：新しく作る
        slots = {Slot(1, 5), Slot(2, 3)};
        d = le::DecideHost(slots, 3, 3, 1);
        LE_ASSERT_INT(Kind::CreateNew, d.kind);
        d = le::DecideHost({}, 10, 1, 0);
        LE_ASSERT_INT(Kind::CreateNew, d.kind);

        // 上限：最も前に使ったものを使い回す
        slots = {Slot(1, 5), Slot(2, 3), Slot(3, 9)};
        d = le::DecideHost(slots, 3, 4, 1);
        LE_ASSERT_INT(Kind::Reuse, d.kind);
        LE_ASSERT_INT(1, d.slot);

        // 表示中のタブ（protect）の部品は、最も前に使ったものでも使い回さない
        slots = {Slot(1, 1), Slot(2, 3), Slot(3, 9)};
        d = le::DecideHost(slots, 3, 4, 1);
        LE_ASSERT_INT(Kind::Reuse, d.kind);
        LE_ASSERT_INT(1, d.slot);

        // 上限を減らした直後（上限より多い）でも、上限として扱う
        slots = {Slot(1, 4), Slot(2, 2), Slot(3, 9), Slot(5, 7)};
        d = le::DecideHost(slots, 2, 4, 3);
        LE_ASSERT_INT(Kind::Reuse, d.kind);
        LE_ASSERT_INT(1, d.slot);

        // 上限 1 で表示中のタブしかない場合は、それを使い回す（上限 0 は 1 として扱う）
        slots = {Slot(1, 5)};
        d = le::DecideHost(slots, 1, 2, 1);
        LE_ASSERT_INT(Kind::Reuse, d.kind);
        LE_ASSERT_INT(0, d.slot);
        d = le::DecideHost({}, 0, 2, 1);
        LE_ASSERT_INT(Kind::CreateNew, d.kind);
        d = le::DecideHost(slots, 0, 2, 1);
        LE_ASSERT_INT(Kind::Reuse, d.kind);
        LE_ASSERT_INT(0, d.slot);
    }

    // UT-26：上限を減らしたとき
    TEST_METHOD(UT26_SlotsToRelease) {
        // 空き → 最も前に使ったものの順。表示中のタブ（protect）は除く
        std::vector<le::PoolSlot> slots = {Slot(1, 10), Slot(0, 2), Slot(2, 1), Slot(3, 7), Slot(4, 5)};
        LE_ASSERT_STR(L"1,2,4", Join(le::SlotsToRelease(slots, 2, 3)));
        LE_ASSERT_STR(L"1", Join(le::SlotsToRelease(slots, 4, 3)));
        // 表示中のタブが最も前に使ったものでも残す
        LE_ASSERT_STR(L"1,4,3", Join(le::SlotsToRelease(slots, 2, 2)));
        // 上限以内なら何もしない
        LE_ASSERT_STR(L"", Join(le::SlotsToRelease(slots, 5, 3)));
        LE_ASSERT_STR(L"", Join(le::SlotsToRelease(slots, 30, 3)));
        // 上限 0 は 1 として扱い、表示中のタブだけを残す
        slots = {Slot(1, 1), Slot(2, 2), Slot(3, 3)};
        LE_ASSERT_STR(L"1,2", Join(le::SlotsToRelease(slots, 0, 1)));
        // 表示中のタブがない（0）ときは、単純に古いものから
        LE_ASSERT_STR(L"0,1", Join(le::SlotsToRelease(slots, 1, 0)));
    }
};

}  // namespace LightExplorerUnitTests
