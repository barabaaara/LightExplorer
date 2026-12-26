// LightExplorerCore: 終了時に、クリップボードをどうするかの判定（LST-09。設計書 4.21）
#include "ClipboardPolicy.h"

namespace le {

ClipboardExitAction DecideClipboardOnExit(const ClipboardState& s) {
    if (!s.ours) return ClipboardExitAction::None;
    // 移動したファイルは元の場所からなくなる。残しておくと、もう一度貼り付けたときにエラーや意図しない移動になる
    if (s.cut && (s.moved || s.inOperation)) return ClipboardExitAction::Clear;
    if (s.hasFiles) return ClipboardExitAction::SaveFiles;
    // ファイルの場所を含まないもの：包んで置き直したデータは、書き出さないと終了とともに消える。
    // それ以外（アドレスバーでコピーした文字列など）は、コピーした時点で実体が入っている
    return s.wrapped ? ClipboardExitAction::SaveAll : ClipboardExitAction::None;
}

}  // namespace le
