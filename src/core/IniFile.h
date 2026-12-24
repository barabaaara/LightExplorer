// LightExplorerCore: INI 形式の読み書き（UTF-8）
#pragma once
#include "CoreCommon.h"

namespace le {

// セクション名・キー名は大文字小文字を区別しない
class IniDocument {
public:
    void Parse(const std::wstring& text);
    std::wstring Serialize() const;

    bool HasSection(std::wstring_view section) const;
    bool Has(std::wstring_view section, std::wstring_view key) const;
    std::wstring Get(std::wstring_view section, std::wstring_view key, std::wstring_view def = L"") const;
    int GetInt(std::wstring_view section, std::wstring_view key, int def) const;
    // セクションの中のキーと値（書かれていた順）。セクションがなければ nullptr
    const std::vector<std::pair<std::wstring, std::wstring>>* Entries(std::wstring_view section) const;
    bool GetBool(std::wstring_view section, std::wstring_view key, bool def) const;

    void Set(std::wstring_view section, std::wstring_view key, std::wstring_view value);
    void SetInt(std::wstring_view section, std::wstring_view key, int value);
    void SetBool(std::wstring_view section, std::wstring_view key, bool value);

private:
    struct Section {
        std::wstring name;
        std::vector<std::pair<std::wstring, std::wstring>> entries;

        // キーの値（なければ nullptr）
        const std::wstring* Value(std::wstring_view key) const;
        // キーがあれば値を置き換え、なければ末尾に加える
        void Put(std::wstring_view key, std::wstring_view value);
    };
    const Section* Find(std::wstring_view section) const;
    // キーの値（セクションかキーがなければ nullptr）
    const std::wstring* FindValue(std::wstring_view section, std::wstring_view key) const;
    Section* FindOrAdd(std::wstring_view section);

    std::vector<Section> sections_;
};

}  // namespace le
