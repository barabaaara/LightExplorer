// LightExplorerCore: 終了時に、クリップボードをどうするかの判定（LST-09。設計書 4.21）
// コピー／切り取りをした時点では、クリップボードには LightExplorer の中のデータへの参照だけが入る。終了すると参照先が
// なくなって貼り付けられなくなるため、必要なデータだけを、終了時に書き出す。
#pragma once
#include "CoreCommon.h"

namespace le {

// 終了するときのクリップボードの状態
struct ClipboardState {
    bool ours = false;         // 置いたのが LightExplorer（ほかのアプリのデータを包んで置き直したものを含む）
    bool wrapped = false;      // 入れ物で包んで置き直したデータ
    bool hasFiles = false;     // ファイルの場所を含む
    bool cut = false;          // 切り取り（貼り付けると移動になる）
    bool moved = false;        // 切り取ったファイルの貼り付け（移動）が済んだ
    bool inOperation = false;  // 貼り付けの実行中
};

enum class ClipboardExitAction {
    None,       // 何もしない（ほかのアプリのデータ、文字列など）
    SaveFiles,  // ファイルの情報だけを書き出す
    SaveAll,    // そのまま（すべての形式を）書き出す
    Clear,      // 空にする
};

ClipboardExitAction DecideClipboardOnExit(const ClipboardState& s);

}  // namespace le
