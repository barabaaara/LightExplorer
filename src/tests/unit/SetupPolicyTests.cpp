// UT-48・49：配布用のファイルの名前の判定、版数の比較とインストールの種類（SetupPolicy。ENV-03・08、MNT-06）
#include "TestCommon.h"
#include "../../app/version.h"
#include "../../core/SetupPolicy.h"

using namespace Microsoft::VisualStudio::CppUnitTestFramework;

namespace LightExplorerUnitTests {

namespace {

// 版数を読んで「1.1.0.0」の形で返す（読めなければ「-」）
std::wstring Parse(const wchar_t* s) {
    le::Version v;
    if (!le::ParseVersion(s, &v)) return L"-";
    return le::Fmt(L"%d.%d.%d.%d", v.part[0], v.part[1], v.part[2], v.part[3]);
}

int Compare(const wchar_t* a, const wchar_t* b) {
    le::Version va, vb;
    LE_ASSERT_TRUE(le::ParseVersion(a, &va));
    LE_ASSERT_TRUE(le::ParseVersion(b, &vb));
    return le::CompareVersions(va, vb);
}

int Kind(bool installed, const wchar_t* oldVersion, const wchar_t* newVersion) {
    return static_cast<int>(le::DecideSetupKind(installed, oldVersion, newVersion));
}

const int kInstall = static_cast<int>(le::SetupKind::Install);
const int kUpdate = static_cast<int>(le::SetupKind::Update);
const int kReinstall = static_cast<int>(le::SetupKind::Reinstall);
const int kDowngrade = static_cast<int>(le::SetupKind::Downgrade);

}  // namespace

TEST_CLASS(SetupPolicyTests) {
public:
    TEST_METHOD(UT48_SetupFileName) {
        LE_ASSERT_TRUE(le::IsSetupFileName(L"LightExplorer_Setup_1.1.0.exe"));
        LE_ASSERT_TRUE(le::IsSetupFileName(L"lightexplorer_SETUP_1.1.0.EXE"));
        LE_ASSERT_TRUE(le::IsSetupFileName(L"LightExplorer_Setup_1.1.0 (1).exe"));
        LE_ASSERT_TRUE(le::IsSetupFileName(L"LightExplorer_Setup.exe"));
        LE_ASSERT_TRUE(le::IsSetupFileName(L"C:\\Users\\user\\Downloads\\LightExplorer_Setup_1.1.0.exe"));

        LE_ASSERT_FALSE(le::IsSetupFileName(L"LightExplorer.exe"));
        LE_ASSERT_FALSE(le::IsSetupFileName(L"LightExplorer_uninstall.exe"));  // アンインストールの後片付け用
        LE_ASSERT_FALSE(le::IsSetupFileName(L"LightExplorerPoC.exe"));
        LE_ASSERT_FALSE(le::IsSetupFileName(L"C:\\LightExplorer_Setup\\LightExplorer.exe"));  // フォルダの名前は見ない
        LE_ASSERT_FALSE(le::IsSetupFileName(L"Setup.exe"));
        LE_ASSERT_FALSE(le::IsSetupFileName(L"C:\\LightExplorer\\Setup.exe"));
        LE_ASSERT_FALSE(le::IsSetupFileName(L""));
    }

    TEST_METHOD(UT49_Version) {
        // 読み取り
        LE_ASSERT_STR(L"1.1.0.0", Parse(L"1.1.0"));
        LE_ASSERT_STR(L"1.2.3.4", Parse(L"1.2.3.4"));
        LE_ASSERT_STR(L"2.0.0.0", Parse(L"2"));
        LE_ASSERT_STR(L"1.10.0.0", Parse(L"  1.10  "));
        LE_ASSERT_STR(L"1.65535.0.0", Parse(L"1.65535"));
        for (const wchar_t* bad : {L"", L" ", L"abc", L"1.", L".1", L"1..2", L"1.1.0b", L"v1.1", L"1.2.3.4.5", L"1.2.3.4.",
                                   L"-1.0", L"1.65536", L"99999999999999999999"}) {
            LE_ASSERT_STR(L"-", Parse(bad));
        }

        // 比較：文字ではなく数字として比べる
        LE_ASSERT_TRUE(Compare(L"1.9.0", L"1.10.0") < 0);
        LE_ASSERT_TRUE(Compare(L"2.0", L"1.99.99") > 0);
        LE_ASSERT_TRUE(Compare(L"1.0.0", L"1.0.0.1") < 0);
        LE_ASSERT_INT(0, Compare(L"1.1", L"1.1.0"));

        // インストールの種類（設計書 3.12）
        LE_ASSERT_INT(kInstall, Kind(false, L"", L"1.1.0"));
        LE_ASSERT_INT(kInstall, Kind(false, L"1.0.0", L"1.1.0"));  // 登録だけが残っていて、exe がないとき
        LE_ASSERT_INT(kUpdate, Kind(true, L"1.0.0", L"1.1.0"));
        LE_ASSERT_INT(kReinstall, Kind(true, L"1.1.0", L"1.1.0"));
        LE_ASSERT_INT(kDowngrade, Kind(true, L"1.2.0", L"1.1.0"));
        LE_ASSERT_INT(kUpdate, Kind(true, L"", L"1.1.0"));  // インストール済みの版数が分からないとき
        LE_ASSERT_INT(kUpdate, Kind(true, L"???", L"1.1.0"));

        // version.h の 2 つの定義が同じ版数か
        const int number[] = {LE_VERSION_NUMBER};
        LE_ASSERT_INT(4, static_cast<int>(sizeof(number) / sizeof(number[0])));
        std::wstring text;
        for (char c : std::string(LE_VERSION_STRING)) text += static_cast<wchar_t>(c);
        LE_ASSERT_STR(le::Fmt(L"%d.%d.%d.%d", number[0], number[1], number[2], number[3]), Parse(text.c_str()));
    }
};

}  // namespace LightExplorerUnitTests
