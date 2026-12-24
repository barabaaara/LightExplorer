// LightExplorerCore: 再起動をすすめるかどうかの判定（REL-05。設計書 4.15）
#include "ResourceAdvisor.h"

namespace le {

void RestartAdvisor::Configure(uint32_t gdiLimit, uint32_t memoryLimitMB) {
    gdiLimit_ = gdiLimit;
    memoryLimitMB_ = memoryLimitMB;
}

bool RestartAdvisor::Exceeded(const ResourceSample& s) const {
    bool gdi = gdiLimit_ > 0 && s.gdi >= gdiLimit_;
    bool memory = memoryLimitMB_ > 0 && s.memoryMB >= static_cast<double>(memoryLimitMB_);
    return gdi || memory;
}

bool RestartAdvisor::Check(const ResourceSample& s) {
    if (showing_ || !Exceeded(s)) return false;
    if (dismissed_) {
        // 閉じた後は、閉じた時点からさらに増えたときだけ、もう一度知らせる
        bool moreGdi = s.gdi >= dismissedAt_.gdi + kRearmGdi;
        bool moreMemory = s.memoryMB >= dismissedAt_.memoryMB + kRearmMB;
        if (!moreGdi && !moreMemory) return false;
    }
    showing_ = true;
    return true;
}

void RestartAdvisor::Dismiss(const ResourceSample& s) {
    showing_ = false;
    dismissed_ = true;
    dismissedAt_ = s;
}

}  // namespace le
