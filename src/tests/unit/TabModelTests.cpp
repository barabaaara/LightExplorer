// UT-18〜24：タブ一覧（TabModel）
#include "TestCommon.h"
#include "../../core/TabModel.h"

using namespace Microsoft::VisualStudio::CppUnitTestFramework;

namespace LightExplorerUnitTests {

namespace {

le::Location Loc(const std::wstring& name, const std::wstring& keyword = L"") {
    le::Location l;
    l.parsingName = L"C:\\t\\" + name;
    l.title = name;
    l.searchKeyword = keyword;
    return l;
}

// タブの並びを「A,B,C」の形にする（名前で表す）
std::wstring Order(const le::TabModel& m) {
    std::wstring s;
    for (size_t i = 0; i < m.Count(); ++i) {
        if (!s.empty()) s += L",";
        s += m.At(i).location.title;
    }
    return s;
}

std::wstring Names(const std::vector<le::Location>& list) {
    std::wstring s;
    for (const auto& l : list) {
        if (!s.empty()) s += L",";
        s += l.title;
    }
    return s;
}

// 名前で指定したタブの ID
uint32_t IdOf(const le::TabModel& m, const std::wstring& title) {
    for (size_t i = 0; i < m.Count(); ++i) {
        if (m.At(i).location.title == title) return m.At(i).id;
    }
    return 0;
}

std::wstring ActiveTitle(le::TabModel& m) { return m.Active() ? m.Active()->location.title : L"(なし)"; }

// A〜(count 個) のタブを作る
le::TabModel MakeTabs(const wchar_t* names) {
    le::TabModel m;
    std::wstring all = names;
    size_t start = 0;
    while (start <= all.size()) {
        size_t comma = all.find(L',', start);
        if (comma == std::wstring::npos) comma = all.size();
        m.Add(Loc(all.substr(start, comma - start)));
        start = comma + 1;
    }
    return m;
}

// 移動をまねる（振り分け → 完了の反映）。移動したタブの ID を返す
uint32_t Navigate(le::TabModel& m, uint32_t id, le::NavKind kind, const le::Location& to) {
    uint32_t target = m.TargetForNavigation(id, kind);
    m.CommitNavigation(target, kind, to);
    return target;
}

}  // namespace

TEST_CLASS(TabModelTests) {
public:
    // UT-18：追加・選択・並べ替え（先頭へ、末尾へ、隣へ）
    TEST_METHOD(UT18_AddSelectMove) {
        le::TabModel m;
        LE_ASSERT_INT(0, m.Count());
        LE_ASSERT_TRUE(m.Active() == nullptr);
        uint32_t a = m.Add(Loc(L"A"));
        m.Add(Loc(L"B"));
        m.Add(Loc(L"C"));
        m.Add(Loc(L"D"));
        // 最初のタブだけが選択され、後から追加しても選択は変わらない
        LE_ASSERT_INT(a, m.ActiveId());
        LE_ASSERT_STR(L"A,B,C,D", Order(m));
        // 位置を指定して追加
        m.Add(Loc(L"E"), 1);
        LE_ASSERT_STR(L"A,E,B,C,D", Order(m));
        m.Add(Loc(L"F"), 99);  // 範囲外は末尾
        LE_ASSERT_STR(L"A,E,B,C,D,F", Order(m));
        LE_ASSERT_STR(L"A", ActiveTitle(m));
        // ID はすべて違う
        for (size_t i = 0; i < m.Count(); ++i) {
            for (size_t j = i + 1; j < m.Count(); ++j) LE_ASSERT_TRUE(m.At(i).id != m.At(j).id);
        }

        // 選択
        uint32_t c = IdOf(m, L"C");
        LE_ASSERT_TRUE(m.Select(c));
        LE_ASSERT_INT(3, m.ActiveIndex());
        LE_ASSERT_FALSE(m.Select(9999));
        LE_ASSERT_INT(c, m.ActiveId());

        // 先頭へ
        m.Move(c, 0);
        LE_ASSERT_STR(L"C,A,E,B,D,F", Order(m));
        // 末尾へ
        m.Move(c, m.Count());
        LE_ASSERT_STR(L"A,E,B,D,F,C", Order(m));
        // 右隣へ（A を D の右へ）
        m.Move(IdOf(m, L"A"), 4);
        LE_ASSERT_STR(L"E,B,D,A,F,C", Order(m));
        // 左隣へ（F を B の左へ）
        m.Move(IdOf(m, L"F"), 1);
        LE_ASSERT_STR(L"E,F,B,D,A,C", Order(m));
        // 位置が変わらない指定・範囲外・ないタブ
        m.Move(IdOf(m, L"B"), 2);
        m.Move(IdOf(m, L"B"), 3);
        LE_ASSERT_STR(L"E,F,B,D,A,C", Order(m));
        m.Move(IdOf(m, L"E"), 100);
        LE_ASSERT_STR(L"F,B,D,A,C,E", Order(m));
        m.Move(9999, 0);
        LE_ASSERT_STR(L"F,B,D,A,C,E", Order(m));

        // 並べ替えても選択は変わらない
        LE_ASSERT_INT(c, m.ActiveId());
        LE_ASSERT_INT(4, m.ActiveIndex());
    }

    // UT-19：選択中のタブを閉じる（中央・右端）
    TEST_METHOD(UT19_CloseActiveSelectsNeighbor) {
        le::TabModel m = MakeTabs(L"A,B,C,D,E");
        // 中央：右隣が選択される
        m.Select(IdOf(m, L"C"));
        LE_ASSERT_INT(le::TabModel::CloseResult::Closed, m.Close(IdOf(m, L"C")));
        LE_ASSERT_STR(L"A,B,D,E", Order(m));
        LE_ASSERT_STR(L"D", ActiveTitle(m));
        // 右端：左隣が選択される
        m.Select(IdOf(m, L"E"));
        LE_ASSERT_INT(le::TabModel::CloseResult::Closed, m.Close(IdOf(m, L"E")));
        LE_ASSERT_STR(L"A,B,D", Order(m));
        LE_ASSERT_STR(L"D", ActiveTitle(m));
        // 左端：右隣が選択される
        m.Select(IdOf(m, L"A"));
        m.Close(IdOf(m, L"A"));
        LE_ASSERT_STR(L"B", ActiveTitle(m));
        // 選択していないタブを閉じても、選択は変わらない
        m.Close(IdOf(m, L"D"));
        LE_ASSERT_STR(L"B", Order(m));
        LE_ASSERT_STR(L"B", ActiveTitle(m));
    }

    // UT-20：最後の 1 タブ、ロック中のタブを閉じる
    TEST_METHOD(UT20_CannotCloseLastOrLocked) {
        le::TabModel m = MakeTabs(L"A");
        LE_ASSERT_INT(le::TabModel::CloseResult::LastTab, m.Close(IdOf(m, L"A")));
        LE_ASSERT_INT(1, m.Count());

        m.Add(Loc(L"B"));
        m.SetLocked(IdOf(m, L"B"), true);
        LE_ASSERT_INT(le::TabModel::CloseResult::Locked, m.Close(IdOf(m, L"B")));
        LE_ASSERT_STR(L"A,B", Order(m));
        LE_ASSERT_INT(le::TabModel::CloseResult::NotFound, m.Close(9999));
        LE_ASSERT_FALSE(m.CanReopen());  // 閉じられなかったものは「開き直す」に入らない

        // ロックを外せば閉じられる
        m.SetLocked(IdOf(m, L"B"), false);
        LE_ASSERT_INT(le::TabModel::CloseResult::Closed, m.Close(IdOf(m, L"B")));
        LE_ASSERT_STR(L"A", Order(m));
    }

    // UT-21：複製
    TEST_METHOD(UT21_Duplicate) {
        le::TabModel m = MakeTabs(L"X,A,Y");
        uint32_t a = IdOf(m, L"A");
        m.CommitNavigation(a, le::NavKind::Normal, Loc(L"A2"));
        m.CommitNavigation(a, le::NavKind::Normal, Loc(L"A3"));
        m.SetLocked(a, true);
        m.Select(IdOf(m, L"Y"));

        uint32_t dup = m.Duplicate(a);
        LE_ASSERT_TRUE(dup != 0 && dup != a);
        // 右隣にでき、場所・履歴が同じで、ロックはなし
        LE_ASSERT_STR(L"X,A3,A3,Y", Order(m));
        LE_ASSERT_INT(2, m.IndexOf(dup));
        const le::TabData* d = m.Find(dup);
        LE_ASSERT_STR(L"C:\\t\\A3", d->location.parsingName);
        LE_ASSERT_STR(L"A,A2", Names(d->history.BackList()));
        LE_ASSERT_FALSE(d->locked);
        LE_ASSERT_TRUE(m.Find(a)->locked);
        // 選択は変わらない
        LE_ASSERT_STR(L"Y", ActiveTitle(m));
        // 複製した後は、それぞれ別に移動できる
        m.CommitNavigation(dup, le::NavKind::Normal, Loc(L"B"));
        LE_ASSERT_STR(L"A3", m.Find(a)->location.title);
        LE_ASSERT_STR(L"A,A2", Names(m.Find(a)->history.BackList()));
        LE_ASSERT_INT(0, m.Duplicate(9999));
    }

    // UT-22：閉じたタブを開き直す（閉じた位置へ、11 件以上閉じた場合）
    TEST_METHOD(UT22_ReopenClosed) {
        le::TabModel m = MakeTabs(L"A,B,C,D");
        uint32_t c = IdOf(m, L"C");
        m.CommitNavigation(c, le::NavKind::Normal, Loc(L"C2"));
        LE_ASSERT_FALSE(m.CanReopen());
        LE_ASSERT_INT(0, m.ReopenClosed());

        m.Close(IdOf(m, L"C2"));
        LE_ASSERT_STR(L"A,B,D", Order(m));
        LE_ASSERT_TRUE(m.CanReopen());
        uint32_t re = m.ReopenClosed();
        // 元の位置に戻り、選択され、履歴も戻る
        LE_ASSERT_STR(L"A,B,C2,D", Order(m));
        LE_ASSERT_INT(re, m.ActiveId());
        LE_ASSERT_STR(L"C", Names(m.Find(re)->history.BackList()));
        LE_ASSERT_FALSE(m.CanReopen());

        // 閉じた後にタブが減って、元の位置がなくなったときは末尾へ
        m.Close(IdOf(m, L"D"));
        m.Close(IdOf(m, L"C2"));
        m.Close(IdOf(m, L"B"));
        LE_ASSERT_STR(L"A", Order(m));
        m.ReopenClosed();  // B（位置 1）
        m.ReopenClosed();  // C2（位置 2）
        m.ReopenClosed();  // D（位置 3）
        LE_ASSERT_STR(L"A,B,C2,D", Order(m));

        // 11 件以上閉じた場合、開き直せるのは直近 10 件まで
        le::TabModel many = MakeTabs(L"T0,T1,T2,T3,T4,T5,T6,T7,T8,T9,T10,T11,T12");
        for (int i = 0; i < 12; ++i) many.Close(IdOf(many, le::Fmt(L"T%d", i)));  // T0〜T11 を閉じる
        LE_ASSERT_STR(L"T12", Order(many));
        int reopened = 0;
        while (many.ReopenClosed() != 0) ++reopened;
        LE_ASSERT_INT(10, reopened);
        // 最も古い T0・T1 は戻らない。戻したものは元の並び
        LE_ASSERT_STR(L"T2,T3,T4,T5,T6,T7,T8,T9,T10,T11,T12", Order(many));
        LE_ASSERT_FALSE(many.CanReopen());
    }

    // UT-23：ロック中のタブの移動の振り分け（通常の移動・戻る・更新・読み込み）
    TEST_METHOD(UT23_LockedTabNavigation) {
        le::TabModel m = MakeTabs(L"A,X");
        uint32_t a = IdOf(m, L"A");
        m.CommitNavigation(a, le::NavKind::Normal, Loc(L"A2"));  // 履歴：A → A2
        m.SetLocked(a, true);

        // 移動（通常・上へ・戻る・進む・検索）は、履歴ごと複製したタブへ回る
        const le::NavKind moves[] = {le::NavKind::Normal, le::NavKind::Up, le::NavKind::Back, le::NavKind::Forward,
                                     le::NavKind::Search};
        for (le::NavKind kind : moves) {
            LE_ASSERT_TRUE(le::IsMove(kind));
            size_t before = m.Count();
            uint32_t target = m.TargetForNavigation(a, kind);
            LE_ASSERT_TRUE(target != a && target != 0);
            LE_ASSERT_INT(before + 1, m.Count());
            LE_ASSERT_INT(m.IndexOf(a) + 1, m.IndexOf(target));  // 右隣
            LE_ASSERT_INT(target, m.ActiveId());                 // 複製したタブが選択される
            LE_ASSERT_FALSE(m.Find(target)->locked);
            LE_ASSERT_STR(L"A2", m.Find(target)->location.title);
            LE_ASSERT_STR(L"A", Names(m.Find(target)->history.BackList()));
            m.Close(target);
        }

        // 更新と読み込みは、そのタブのまま
        const le::NavKind stays[] = {le::NavKind::Refresh, le::NavKind::Load};
        for (le::NavKind kind : stays) {
            LE_ASSERT_FALSE(le::IsMove(kind));
            size_t before = m.Count();
            LE_ASSERT_INT(a, m.TargetForNavigation(a, kind));
            LE_ASSERT_INT(before, m.Count());
        }

        // 移動を完了しても、ロック中のタブは元の場所のまま
        uint32_t moved = Navigate(m, a, le::NavKind::Normal, Loc(L"B"));
        LE_ASSERT_STR(L"A2", m.Find(a)->location.title);
        LE_ASSERT_STR(L"A", Names(m.Find(a)->history.BackList()));
        LE_ASSERT_STR(L"B", m.Find(moved)->location.title);
        LE_ASSERT_STR(L"A,A2", Names(m.Find(moved)->history.BackList()));
        LE_ASSERT_TRUE(m.Find(a)->locked);

        // ロックしていないタブは、そのタブのまま
        uint32_t x = IdOf(m, L"X");
        LE_ASSERT_INT(x, m.TargetForNavigation(x, le::NavKind::Normal));
        LE_ASSERT_INT(0, m.TargetForNavigation(9999, le::NavKind::Normal));
    }

    // UT-24：移動の完了の反映（通常・上へ・検索・戻る・進む・読み込み）
    TEST_METHOD(UT24_CommitNavigation) {
        le::TabModel m;
        uint32_t t = m.Add(le::Location());  // 場所がまだないタブ
        // 最初の読み込み：履歴には積まない
        m.CommitNavigation(t, le::NavKind::Load, Loc(L"A"));
        LE_ASSERT_FALSE(m.Find(t)->history.CanBack());
        // 通常の移動
        m.CommitNavigation(t, le::NavKind::Normal, Loc(L"A\\B"));
        LE_ASSERT_STR(L"A", Names(m.Find(t)->history.BackList()));
        // 同じ場所への移動（大文字小文字の違いだけ）は積まない
        le::Location same = Loc(L"a\\b");
        m.CommitNavigation(t, le::NavKind::Normal, same);
        LE_ASSERT_STR(L"A", Names(m.Find(t)->history.BackList()));
        LE_ASSERT_STR(L"a\\b", m.Find(t)->location.title);
        // 上へ
        m.CommitNavigation(t, le::NavKind::Up, Loc(L"A"));
        LE_ASSERT_STR(L"A,a\\b", Names(m.Find(t)->history.BackList()));
        // 検索（同じフォルダでも、検索結果は別の場所として積む）
        m.CommitNavigation(t, le::NavKind::Search, Loc(L"A", L"report"));
        LE_ASSERT_STR(L"A,a\\b,A", Names(m.Find(t)->history.BackList()));
        LE_ASSERT_TRUE(m.Find(t)->location.IsSearch());
        // 戻る（検索の前の場所へ）
        m.CommitNavigation(t, le::NavKind::Back, Loc(L"A"));
        LE_ASSERT_STR(L"A,a\\b", Names(m.Find(t)->history.BackList()));
        LE_ASSERT_STR(L"A", Names(m.Find(t)->history.ForwardList()));
        LE_ASSERT_TRUE(m.Find(t)->history.ForwardTarget().IsSearch());
        LE_ASSERT_FALSE(m.Find(t)->location.IsSearch());
        // 進む（検索結果へ）
        m.CommitNavigation(t, le::NavKind::Forward, Loc(L"A", L"report"));
        LE_ASSERT_STR(L"A,a\\b,A", Names(m.Find(t)->history.BackList()));
        LE_ASSERT_FALSE(m.Find(t)->history.CanForward());
        // 更新・読み込み：場所は置き換わるが、履歴は変わらない
        m.CommitNavigation(t, le::NavKind::Refresh, Loc(L"A", L"report"));
        m.CommitNavigation(t, le::NavKind::Load, Loc(L"A", L"report"));
        LE_ASSERT_STR(L"A,a\\b,A", Names(m.Find(t)->history.BackList()));
        // 表示名だけの更新
        m.UpdateTitle(t, L"「report」の検索結果");
        LE_ASSERT_STR(L"「report」の検索結果", m.Find(t)->location.title);
        LE_ASSERT_STR(L"A,a\\b,A", Names(m.Find(t)->history.BackList()));
        // ないタブには何もしない
        m.CommitNavigation(9999, le::NavKind::Normal, Loc(L"Z"));
        LE_ASSERT_INT(1, m.Count());
    }
};

}  // namespace LightExplorerUnitTests
