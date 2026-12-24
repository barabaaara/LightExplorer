// LightExplorerCore: 再起動をすすめるかどうかの判定（REL-05。設計書 4.15）
// 右クリックメニューと貼り付けのたびに Windows の内部で増える資源（GDI オブジェクト、メモリ）は本アプリでは減らせないため、
// 一定の量を超えたら再起動をすすめる。
#pragma once
#include "CoreCommon.h"

namespace le {

// ある時点の資源の量
struct ResourceSample {
    uint32_t gdi = 0;      // GDI オブジェクトの数
    double memoryMB = 0;   // プライベート メモリ（コミット サイズ）
};

class RestartAdvisor {
public:
    static constexpr uint32_t kRearmGdi = 1000;  // 閉じた後、さらにこれだけ増えたら、もう一度知らせる
    static constexpr double kRearmMB = 100;

    // gdiLimit・memoryLimitMB：しきい値（0 は判定しない）
    void Configure(uint32_t gdiLimit, uint32_t memoryLimitMB);
    // しきい値以上か
    bool Exceeded(const ResourceSample& s) const;
    // 定期的に呼ぶ。お知らせを新しく出すべきときに true（出している間は false）
    bool Check(const ResourceSample& s);
    // 利用者がお知らせを閉じた（その時点の量を覚える）
    void Dismiss(const ResourceSample& s);
    bool Showing() const { return showing_; }

private:
    uint32_t gdiLimit_ = 0;
    uint32_t memoryLimitMB_ = 0;
    bool showing_ = false;
    bool dismissed_ = false;
    ResourceSample dismissedAt_;
};

}  // namespace le
