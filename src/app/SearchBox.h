// LightExplorer: 検索ボックス（文字の上下の位置、虫眼鏡、「×」ボタン。NAV-10。設計書 3.4）
//
// Windows 標準の 1 行のテキストボックス（EDIT）に処理を足して作る。1 行のテキストボックスは文字を上詰めで描くため、
// 文字を書く範囲（クライアント領域）の高さを文字の高さちょうどにして上下の中央に置き、余白・枠・虫眼鏡・「×」ボタンを
// 非クライアント領域に自前で描く
#pragma once
#include "AppCommon.h"

namespace SearchBox {
// 検索ボックスを作る（文字が変わると、親に EN_CHANGE が届く。そのときに SyncClearButton を呼ぶこと）
HWND Create(HWND parent, int controlId);
// text：入力する文字、icon：虫眼鏡、clear：「×」（持ち主は呼び出し元）
void SetFonts(HWND box, HFONT text, HFONT icon, HFONT clear);
// 文字の有無に合わせて「×」を出す・消す
void SyncClearButton(HWND box);
}  // namespace SearchBox
