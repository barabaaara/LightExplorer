// UT-30：再起動のおすすめの判定（RestartAdvisor。REL-05）
#include "TestCommon.h"
#include "../../core/ResourceAdvisor.h"

using namespace Microsoft::VisualStudio::CppUnitTestFramework;

namespace LightExplorerUnitTests {

namespace {

le::ResourceSample Sample(uint32_t gdi, double memoryMB) {
    le::ResourceSample s;
    s.gdi = gdi;
    s.memoryMB = memoryMB;
    return s;
}

}  // namespace

TEST_CLASS(ResourceAdvisorTests) {
public:
    // UT-30：しきい値の前後、0（判定しない）、表示中、閉じた後にさらに増えた場合
    TEST_METHOD(UT30_RestartAdvice) {
        le::RestartAdvisor a;
        a.Configure(5000, 500);

        // しきい値の手前では出さない。GDI・メモリのどちらかがしきい値以上なら出す
        LE_ASSERT_FALSE(a.Check(Sample(4999, 499.9)));
        LE_ASSERT_FALSE(a.Showing());
        LE_ASSERT_TRUE(a.Exceeded(Sample(5000, 0)));
        LE_ASSERT_TRUE(a.Exceeded(Sample(0, 500)));
        LE_ASSERT_TRUE(a.Check(Sample(5000, 100)));
        LE_ASSERT_TRUE(a.Showing());
        // 出している間は、もう一度「出す」とは判定しない
        LE_ASSERT_FALSE(a.Check(Sample(9000, 900)));

        // 閉じた後は、閉じた時点から GDI +1,000 個、またはメモリ +100 MB になるまで出さない
        a.Dismiss(Sample(5000, 100));
        LE_ASSERT_FALSE(a.Showing());
        LE_ASSERT_FALSE(a.Check(Sample(5999, 199.9)));
        LE_ASSERT_TRUE(a.Check(Sample(6000, 150)));
        a.Dismiss(Sample(6000, 150));
        LE_ASSERT_FALSE(a.Check(Sample(6999, 249.9)));
        LE_ASSERT_TRUE(a.Check(Sample(6100, 250)));
        a.Dismiss(Sample(6100, 250));
        // 閉じた後に減った（しきい値を下回った）場合も出さない
        LE_ASSERT_FALSE(a.Check(Sample(100, 10)));

        // メモリだけで判定する（GDI は 0＝判定しない）
        le::RestartAdvisor memoryOnly;
        memoryOnly.Configure(0, 500);
        LE_ASSERT_FALSE(memoryOnly.Check(Sample(9999, 499.99)));
        LE_ASSERT_TRUE(memoryOnly.Check(Sample(0, 500)));

        // GDI だけで判定する（メモリは 0＝判定しない）
        le::RestartAdvisor gdiOnly;
        gdiOnly.Configure(5000, 0);
        LE_ASSERT_FALSE(gdiOnly.Check(Sample(4999, 100000)));
        LE_ASSERT_TRUE(gdiOnly.Check(Sample(5000, 0)));

        // 両方 0 なら出さない
        le::RestartAdvisor off;
        off.Configure(0, 0);
        LE_ASSERT_FALSE(off.Exceeded(Sample(100000, 100000)));
        LE_ASSERT_FALSE(off.Check(Sample(100000, 100000)));

        // しきい値 1（UI テストで使う小さい値）
        le::RestartAdvisor tiny;
        tiny.Configure(1, 0);
        LE_ASSERT_TRUE(tiny.Check(Sample(1, 0)));
    }
};

}  // namespace LightExplorerUnitTests
