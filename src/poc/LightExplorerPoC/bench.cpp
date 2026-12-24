// LightExplorer 試作: 自動計測（1 つの設定についての計測手順と集計）
#include "bench.h"

namespace {
const double kTargetStartupMs = 1000;  // PERF-03
const double kTargetOpMs = 300;        // PERF-04・07
const double kTargetMemMB = 180;       // PERF-01
const UINT kSettleMs = 250;            // 操作と操作の間の待ち時間
const UINT kMemSettleMs = 1500;        // メモリ測定前の待ち時間

struct Stat {
    int count = 0;
    double sum = 0;
    double max = 0;
    int over = 0;
    void Add(double v) {
        ++count;
        sum += v;
        if (v > max) max = v;
        if (v > kTargetOpMs) ++over;
    }
    std::wstring Text() const {
        if (count == 0) return L"該当なし";
        return Fmt(L"%d 回　平均 %.0f ms／最大 %.0f ms／0.3 秒超え %d 回", count, sum / count, max, over);
    }
};

const wchar_t* Mark(bool ok) { return ok ? L"○" : L"×"; }
}  // namespace

Bench::Bench(MainWindow* w, const Config& cfg) : w_(w), cfg_(cfg) {}

std::wstring Bench::OutDir() const { return cfg_.outDir.empty() ? ResultsDir() : cfg_.outDir; }

void Bench::Start(double startupMs, const MeasureResult& first) {
    startupMs_ = startupMs;
    startupOk_ = first.ok;
    if (cfg_.quick) {
        AppendText(OutDir() + L"\\summary.txt",
                   Fmt(L"ウォームアップ起動（計測対象外）: %.0f ms\n", startupMs_));
        w_->Close();
        return;
    }
    csv_ = OutDir() + L"\\bench_" + ConfigFileTag(cfg_) + L".csv";
    AppendText(csv_, L"フェーズ,操作,保持中,結果,ナビゲーション完了ms,表示完了ms,項目数,列挙完了通知\n");
    BuildSteps();
    idx_ = 0;
    Next(kMemSettleMs);
}

void Bench::AddNavSet(const std::wstring& phase) {
    std::wstring root = BenchRoot();
    steps_.push_back({Kind::Nav, 0, root, phase, L"移動: bench"});
    steps_.push_back({Kind::Nav, 0, root + L"\\files1000", phase, L"移動: files1000（1,000 項目）"});
    steps_.push_back({Kind::Back, 0, L"", phase, L"戻る"});
    steps_.push_back({Kind::Forward, 0, L"", phase, L"進む"});
    steps_.push_back({Kind::Up, 0, L"", phase, L"上へ"});
    steps_.push_back({Kind::Nav, 0, root + L"\\tree", phase, L"移動: tree"});
    steps_.push_back({Kind::Nav, 0, root + L"\\tree\\a", phase, L"移動: tree\\a"});
    steps_.push_back({Kind::Nav, 0, root + L"\\tree\\a\\b", phase, L"移動: tree\\a\\b"});
    steps_.push_back({Kind::Up, 0, L"", phase, L"上へ"});
    steps_.push_back({Kind::Back, 0, L"", phase, L"戻る"});
    steps_.push_back({Kind::Nav, 0, root + L"\\small", phase, L"移動: small（50 項目）"});
    steps_.push_back({Kind::Back, 0, L"", phase, L"戻る"});
}

void Bench::BuildSteps() {
    int n = w_->TabCount();
    steps_.push_back({Kind::Mem, 0, L"", L"", L"起動直後"});
    // 全タブを 1 周（初めて開くタブ）
    for (int i = 1; i < n; ++i) steps_.push_back({Kind::Switch, i, L"", L"タブ一巡1", L""});
    if (n > 1) steps_.push_back({Kind::Switch, 0, L"", L"タブ一巡1", L""});
    steps_.push_back({Kind::Mem, 0, L"", L"", L"タブ一巡1の後"});
    // よく使う数タブの行き来（保持数 N が効く場面）
    if (n >= 3) {
        for (int i : {1, 0, 1, 2, 0, 2, 1, 0}) steps_.push_back({Kind::Switch, i, L"", L"タブ行き来", L""});
    }
    // 全タブをもう 1 周
    for (int i = 1; i < n; ++i) steps_.push_back({Kind::Switch, i, L"", L"タブ一巡2", L""});
    if (n > 1) steps_.push_back({Kind::Switch, 0, L"", L"タブ一巡2", L""});
    steps_.push_back({Kind::Mem, 0, L"", L"", L"タブ一巡2の後"});
    // フォルダ移動・戻る/進む・上へ
    AddNavSet(L"フォルダ移動1");
    AddNavSet(L"フォルダ移動2");
    steps_.push_back({Kind::Mem, 0, L"", L"", L"フォルダ移動の後"});
    steps_.push_back({Kind::Done, 0, L"", L"", L""});
}

void Bench::Next(UINT delayMs) {
    if (idx_ < steps_.size() && steps_[idx_].kind == Kind::Mem) delayMs = std::max(delayMs, kMemSettleMs);
    w_->SetBenchTimer(delayMs);
}

void Bench::OnTimer() { RunCurrent(); }

void Bench::RunCurrent() {
    if (idx_ >= steps_.size()) return;
    Step& s = steps_[idx_];
    switch (s.kind) {
    case Kind::Mem:
        mems_.push_back({s.label, GetMemInfo()});
        ++idx_;
        Next(kSettleMs);
        return;
    case Kind::Done:
        Finish();
        return;
    case Kind::Switch:
        s.label = L"タブ切替: " + w_->TabTitle(s.tab);
        waiting_ = true;
        w_->ActivateTab(s.tab);
        return;
    case Kind::Nav:
        waiting_ = true;
        w_->NavigatePath(s.path);
        return;
    case Kind::Back:
        waiting_ = true;
        w_->NavigateCommand(SBSP_NAVIGATEBACK);
        return;
    case Kind::Forward:
        waiting_ = true;
        w_->NavigateCommand(SBSP_NAVIGATEFORWARD);
        return;
    case Kind::Up:
        waiting_ = true;
        w_->NavigateCommand(SBSP_PARENT);
        return;
    }
}

void Bench::OnMeasured(const MeasureResult& r) {
    if (!waiting_ || idx_ >= steps_.size()) return;
    waiting_ = false;
    const Step& s = steps_[idx_];
    recs_.push_back({s.phase, s.label, s.kind == Kind::Switch, r});
    std::wstring label = s.label;
    std::replace(label.begin(), label.end(), L',', L'、');
    AppendText(csv_, Fmt(L"%ls,%ls,%ls,%ls,%.1f,%.1f,%d,%ls\n", s.phase.c_str(), label.c_str(),
                         r.cached ? L"はい" : L"いいえ", r.ok ? L"成功" : L"失敗", r.navMs, r.doneMs, r.items,
                         r.enumEvent ? L"あり" : L"なし"));
    ++idx_;
    Next(kSettleMs);
}

void Bench::Finish() {
    Stat swCached, swUncached, swUncachedSmall, nav1, nav2;
    int noEnum = 0;
    std::vector<const Rec*> failed, slow;
    for (const auto& rec : recs_) {
        const MeasureResult& r = rec.r;
        if (!r.ok) {
            failed.push_back(&rec);
            continue;
        }
        if (!r.cached && !r.enumEvent) ++noEnum;
        if (r.doneMs > kTargetOpMs) slow.push_back(&rec);
        if (rec.isSwitch) {
            if (r.cached) {
                swCached.Add(r.doneMs);
            } else {
                swUncached.Add(r.doneMs);
                if (r.items >= 0 && r.items <= 1000) swUncachedSmall.Add(r.doneMs);
            }
        } else if (rec.phase == L"フォルダ移動1") {
            nav1.Add(r.doneMs);
        } else {
            nav2.Add(r.doneMs);
        }
    }
    double maxMem = 0;
    for (const auto& m : mems_) maxMem = std::max(maxMem, m.second.privateWsMB);

    std::wstring s;
    s += L"\n==================================================\n";
    s += L"設定: " + ConfigLabel(cfg_) + L"\n";
    s += L"==================================================\n";
    s += Fmt(L"タブ: %d 件", w_->TabCount());
    if (!w_->SkippedTabs().empty()) {
        s += L"（開けなかったフォルダ: ";
        for (size_t i = 0; i < w_->SkippedTabs().size(); ++i) s += (i ? L"、" : L"") + w_->SkippedTabs()[i];
        s += L"）";
    }
    s += L"\n";
    s += Fmt(L"起動時間: %.0f ms%ls　[目標 1 秒以内: %ls]\n", startupMs_, startupOk_ ? L"" : L"（最初のタブの表示に失敗）",
             Mark(startupOk_ && startupMs_ <= kTargetStartupMs));
    s += L"メモリ:\n";
    for (const auto& m : mems_) s += Fmt(L"  %-12ls %ls\n", m.first.c_str(), MemText(m.second).c_str());
    s += Fmt(L"  → プライベートWS の最大: %.1f MB　[目標 180 MB 以下: %ls]\n", maxMem, Mark(maxMem <= kTargetMemMB));
    s += L"タブ切り替え（保持中のタブ）: " + swCached.Text() + L"\n";
    s += L"タブ切り替え（保持していないタブ）: " + swUncached.Text() + L"\n";
    s += L"　うち 1,000 項目以下のフォルダ: " + swUncachedSmall.Text() + L"\n";
    s += L"フォルダ移動・戻る/進む・上へ（1 回目）: " + nav1.Text() + L"\n";
    s += L"フォルダ移動・戻る/進む・上へ（2 回目）: " + nav2.Text() + L"\n";
    s += Fmt(L"列挙完了の通知が来なかった操作: %d 回（ナビゲーション完了までの時間で代用）\n", noEnum);
    s += Fmt(L"失敗した操作: %d 回\n", static_cast<int>(failed.size()));
    for (const Rec* f : failed) s += L"  - " + f->phase + L" " + f->label + L"\n";
    s += Fmt(L"0.3 秒を超えた操作: %d 回\n", static_cast<int>(slow.size()));
    for (const Rec* sl : slow) {
        s += Fmt(L"  - %ls %ls（%d 項目）%.0f ms\n", sl->phase.c_str(), sl->label.c_str(), sl->r.items,
                 sl->r.doneMs);
    }
    AppendText(OutDir() + L"\\summary.txt", s);
    w_->Close();
}
