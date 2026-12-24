// UT-15〜17・40：戻る／進むの履歴（History）
#include "TestCommon.h"
#include "../../core/TabModel.h"

using namespace Microsoft::VisualStudio::CppUnitTestFramework;

namespace LightExplorerUnitTests {

namespace {

le::Location Loc(const std::wstring& name) {
    le::Location l;
    l.parsingName = L"C:\\t\\" + name;
    l.title = name;
    return l;
}

// 履歴の並び（古い順）を「A,B,C」の形にする
std::wstring Names(const std::vector<le::Location>& list) {
    std::wstring s;
    for (const auto& l : list) {
        if (!s.empty()) s += L",";
        s += l.title;
    }
    return s;
}

// 画面の動きをまねる：今の場所を持ち、移動・戻る・進むをする
struct Browser {
    le::History h;
    le::Location current;

    void Navigate(const std::wstring& name) {
        h.RecordNavigate(current);
        current = Loc(name);
    }
    void Back() {
        le::Location target = h.BackTarget();
        h.CommitBack(current);
        current = target;
    }
    void Forward() {
        le::Location target = h.ForwardTarget();
        h.CommitForward(current);
        current = target;
    }
};

}  // namespace

TEST_CLASS(HistoryTests) {
public:
    // UT-15：通常の移動
    TEST_METHOD(UT15_NormalNavigation) {
        Browser b;
        b.Navigate(L"A");  // 最初の場所（今の場所が空なので、何も積まない）
        LE_ASSERT_FALSE(b.h.CanBack());
        LE_ASSERT_FALSE(b.h.CanForward());

        b.Navigate(L"B");
        b.Navigate(L"C");
        LE_ASSERT_TRUE(b.h.CanBack());
        LE_ASSERT_FALSE(b.h.CanForward());
        LE_ASSERT_STR(L"A,B", Names(b.h.BackList()));
        LE_ASSERT_STR(L"B", b.h.BackTarget().title);

        // 戻った後に通常の移動をすると「進む」は空になる
        b.Back();
        LE_ASSERT_TRUE(b.h.CanForward());
        b.Navigate(L"D");
        LE_ASSERT_FALSE(b.h.CanForward());
        LE_ASSERT_STR(L"A,B", Names(b.h.BackList()));
        LE_ASSERT_STR(L"D", b.current.title);

        b.h.Clear();
        LE_ASSERT_FALSE(b.h.CanBack());
        LE_ASSERT_FALSE(b.h.CanForward());
    }

    // UT-16：戻る・進むの往復
    TEST_METHOD(UT16_BackAndForward) {
        Browser b;
        b.Navigate(L"A");
        b.Navigate(L"B");
        b.Navigate(L"C");
        b.Navigate(L"D");

        b.Back();
        LE_ASSERT_STR(L"C", b.current.title);
        b.Back();
        LE_ASSERT_STR(L"B", b.current.title);
        b.Back();
        LE_ASSERT_STR(L"A", b.current.title);
        LE_ASSERT_FALSE(b.h.CanBack());
        LE_ASSERT_STR(L"D,C,B", Names(b.h.ForwardList()));  // 末尾が次に進む先
        LE_ASSERT_STR(L"B", b.h.ForwardTarget().title);

        b.Forward();
        LE_ASSERT_STR(L"B", b.current.title);
        b.Forward();
        LE_ASSERT_STR(L"C", b.current.title);
        LE_ASSERT_STR(L"A,B", Names(b.h.BackList()));
        LE_ASSERT_STR(L"D", Names(b.h.ForwardList()));
        b.Back();
        LE_ASSERT_STR(L"B", b.current.title);
        b.Forward();
        b.Forward();
        LE_ASSERT_STR(L"D", b.current.title);
        LE_ASSERT_FALSE(b.h.CanForward());
        LE_ASSERT_STR(L"A,B,C", Names(b.h.BackList()));

        // 履歴が空のときの戻る／進むの完了は、何もしない
        le::History empty;
        empty.CommitBack(Loc(L"X"));
        empty.CommitForward(Loc(L"X"));
        LE_ASSERT_FALSE(empty.CanBack());
        LE_ASSERT_FALSE(empty.CanForward());
    }

    // UT-17：51 件以上の移動
    TEST_METHOD(UT17_LimitPerDirection) {
        Browser b;
        for (int i = 0; i <= 60; ++i) b.Navigate(le::Fmt(L"P%d", i));  // P0〜P60（61 か所）
        LE_ASSERT_INT(le::History::kMax, 50);
        LE_ASSERT_INT(50, b.h.BackList().size());
        // 古いものから捨てる（P0〜P9 は消え、P10〜P59 が残る）
        LE_ASSERT_STR(L"P10", b.h.BackList().front().title);
        LE_ASSERT_STR(L"P59", b.h.BackList().back().title);

        // 50 回戻ると「進む」が 50 件になり、「戻る」は空になる
        for (int i = 0; i < 50; ++i) b.Back();
        LE_ASSERT_STR(L"P10", b.current.title);
        LE_ASSERT_FALSE(b.h.CanBack());
        LE_ASSERT_INT(50, b.h.ForwardList().size());
        LE_ASSERT_STR(L"P60", b.h.ForwardList().front().title);

        // 何度移動しても、各方向 50 件を超えない
        for (int i = 0; i < 200; ++i) {
            b.Navigate(le::Fmt(L"Q%d", i));
            if (i % 3 == 0) b.Back();
            LE_ASSERT_TRUE(b.h.BackList().size() <= 50);
            LE_ASSERT_TRUE(b.h.ForwardList().size() <= 50);
        }
    }

    // UT-40：保存した履歴を戻す（RST-07）：同じ並びに戻り、戻る/進むで行き来できる。各方向 50 件まで。空の場所は入れない
    TEST_METHOD(UT40_Restore) {
        Browser src;
        src.Navigate(L"A");
        src.Navigate(L"B");
        src.Navigate(L"C");
        src.Navigate(L"D");
        src.Back();  // 今は C。戻る：A,B／進む：D
        Browser b;
        b.h.Restore(src.h.BackList(), src.h.ForwardList());
        b.current = src.current;
        LE_ASSERT_STR(L"A,B", Names(b.h.BackList()));
        LE_ASSERT_STR(L"D", Names(b.h.ForwardList()));
        b.Back();
        LE_ASSERT_STR(L"B", b.current.title);
        b.Back();
        LE_ASSERT_STR(L"A", b.current.title);
        LE_ASSERT_FALSE(b.h.CanBack());
        b.Forward();
        b.Forward();
        b.Forward();
        LE_ASSERT_STR(L"D", b.current.title);
        LE_ASSERT_FALSE(b.h.CanForward());

        // 戻す前の履歴は消える。各方向 50 件を超える分は古いものから捨てる。空の場所は入れない
        std::vector<le::Location> many;
        for (int i = 0; i < 60; ++i) many.push_back(Loc(le::Fmt(L"P%d", i)));
        many.insert(many.begin() + 30, le::Location());
        b.h.Restore(many, {le::Location(), Loc(L"F")});
        LE_ASSERT_INT(50, b.h.BackList().size());
        LE_ASSERT_STR(L"P10", b.h.BackList().front().title);
        LE_ASSERT_STR(L"P59", b.h.BackList().back().title);
        LE_ASSERT_STR(L"F", Names(b.h.ForwardList()));
        b.h.Restore({}, {});
        LE_ASSERT_FALSE(b.h.CanBack());
        LE_ASSERT_FALSE(b.h.CanForward());
    }
};

}  // namespace LightExplorerUnitTests
