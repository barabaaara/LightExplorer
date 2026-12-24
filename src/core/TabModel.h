// LightExplorerCore: 場所・履歴・タブ一覧（画面に依存しない）
#pragma once
#include "CoreCommon.h"

namespace le {

// 場所（タブが開いているフォルダ）
struct Location {
    std::wstring parsingName;    // 解析名（パス、または ::{...} 形式）。検索結果のときは検索したフォルダ
    std::wstring title;          // 表示名
    std::wstring searchKeyword;  // 空でなければ「parsingName のフォルダを searchKeyword で検索した結果」

    bool Empty() const { return parsingName.empty(); }
    bool IsSearch() const { return !searchKeyword.empty(); }
    bool SameAs(const Location& o) const;
};

// 戻る／進むの履歴（各方向とも最大 kMax 件。古いものから捨てる）
class History {
public:
    static constexpr size_t kMax = 50;

    bool CanBack() const { return !back_.empty(); }
    bool CanForward() const { return !forward_.empty(); }
    const Location& BackTarget() const { return back_.back(); }
    const Location& ForwardTarget() const { return forward_.back(); }
    // 通常の移動：今の場所を「戻る」に積み、「進む」を空にする
    void RecordNavigate(const Location& from);
    // 戻る／進むの完了：今の場所を反対側に積み、移動先を取り除く
    void CommitBack(const Location& from);
    void CommitForward(const Location& from);
    const std::vector<Location>& BackList() const { return back_; }        // 末尾が最も新しい
    const std::vector<Location>& ForwardList() const { return forward_; }  // 末尾が最も新しい
    void Clear();
    // 保存しておいた履歴を戻す（RST-07。並びは BackList／ForwardList と同じ。各方向 kMax 件を超える分は古いものから捨て、
    // 空の場所は入れない）
    void Restore(const std::vector<Location>& back, const std::vector<Location>& forward);

private:
    static void PushLimited(std::vector<Location>& list, const Location& loc);
    std::vector<Location> back_;
    std::vector<Location> forward_;
};

enum class NavKind {
    Normal,   // アドレスバー、ファイル一覧のダブルクリック、ナビゲーション ウィンドウなど
    Up,       // 上へ（履歴の扱いは Normal と同じ）
    Back,     // 戻る
    Forward,  // 進む
    Search,   // 検索（履歴の扱いは Normal と同じ）
    Load,     // タブの表示のための読み込み（移動ではない。履歴もロックも関係しない）
    Refresh,  // 更新（移動ではない）
};

// 履歴とロックの対象になる「移動」かどうか
bool IsMove(NavKind kind);

struct TabData {
    uint32_t id = 0;
    Location location;
    History history;
    bool locked = false;
};

class TabModel {
public:
    static constexpr size_t kMaxClosed = 10;

    size_t Count() const { return tabs_.size(); }
    const TabData& At(size_t index) const { return tabs_[index]; }
    TabData* Find(uint32_t id);
    const TabData* Find(uint32_t id) const;
    int IndexOf(uint32_t id) const;

    uint32_t ActiveId() const { return activeId_; }
    int ActiveIndex() const { return IndexOf(activeId_); }
    TabData* Active() { return Find(activeId_); }
    const TabData* Active() const { return Find(activeId_); }

    // index < 0 のときは末尾に追加する。選択は変えない（最初の 1 つだけは選択する）
    uint32_t Add(const Location& loc, int index = -1);
    // 場所・履歴・ロックをコピーしたタブを右隣に追加する（ロックは外す）。選択は変えない
    uint32_t Duplicate(uint32_t id);

    enum class CloseResult { Closed, LastTab, Locked, NotFound };
    // 選択中のタブを閉じたときは、右隣（なければ左隣）を選択する
    CloseResult Close(uint32_t id);
    bool CanReopen() const { return !closed_.empty(); }
    // 閉じたタブを開き直す（閉じたときの位置へ。選択もする）。開き直したタブの ID を返す（なければ 0）
    uint32_t ReopenClosed();
    // insertBefore: 今の並びで「この位置の前に入れる」（Count() なら末尾）
    void Move(uint32_t id, size_t insertBefore);
    void SetLocked(uint32_t id, bool locked);
    bool Select(uint32_t id);

    // 移動の振り分け：ロック中のタブで「移動」をするときは、履歴ごと複製したタブを右隣に作り、
    // その ID を返す（複製したタブはロックなし・選択済み）。それ以外は id をそのまま返す
    uint32_t TargetForNavigation(uint32_t id, NavKind kind);
    // 移動の完了を反映する（履歴の更新と、場所の置き換え）
    void CommitNavigation(uint32_t id, NavKind kind, const Location& newLocation);
    // 場所の表示名だけを更新する（履歴は変えない）
    void UpdateTitle(uint32_t id, const std::wstring& title);

private:
    struct ClosedTab {
        TabData data;
        size_t index;
    };
    std::vector<TabData> tabs_;
    std::vector<ClosedTab> closed_;  // 末尾が最も新しい
    uint32_t activeId_ = 0;
    uint32_t nextId_ = 1;
};

}  // namespace le
