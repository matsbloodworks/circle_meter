# 50. トレーサビリティマトリクス

| 項目 | 内容 |
|---|---|
| 文書ID | `DOC-50` |
| プロセス | SYS.2/SYS.3/SWE.1/SWE.2 の双方向トレーサビリティ |
| 版 | 0.1 (Draft) |
| 最終更新 | 2026-11-23 |

---

## 1. 前方トレース（STK → SYS → SWR → SWA/SWD → 検証）

| STK | SYS | SWR | SWA / SWD | 検証 |
|---|---|---|---|---|
| `STK-01` 周辺視野で判別 | `SYS-10`,`SYS-12`,`SYS-13`,`SYS-21`,`SYS-22` | `SWR-42`,`SWR-43`,`SWR-44`,`SWR-49`,`SWR-50`,`SWR-11`,`SWR-29`,`SWR-51` | `SWA-22`/`SWD-08` LambdaRing, `SWD-10` BigNumber, `SWD-12` PageNeedle, `SWD-13` LambdaSensorState | `UT-17`,`UT-20`,`UT-21`,`UT-22`,`UT-23`,`IT-17`,`QT-02`,`QT-03`,`QT-08` |
| `STK-02` 外周バー + 色変化 | `SYS-10`,`SYS-11`,`SYS-17` | `SWR-27`,`SWR-42` | `SWA-05` Units, `SWD-08` | `UT-05`,`QT-02` |
| `STK-03` 排気温度監視・警告 | `SYS-04`,`SYS-15`,`SYS-16` | `SWR-08`,`SWR-28`,`SWR-46` | `SWA-03`,`SWA-05`,`SWA-22` | `UT-03`,`UT-07`,`QT-05` |
| `STK-04` AFR / λ 切替 | `SYS-14`,`SYS-31` | `SWR-25`,`SWR-45` | `SWA-05`,`SWA-21` | `UT-06`,`IT-06` |
| `STK-05` 滑らかな更新 | `SYS-12`,`SYS-13` | `SWR-24`,`SWR-43` | `SWA-05` Lpf1, `SWA-20`/`SWD-11` LvglPort | `UT-11`,`QT-03`,`QT-04` |
| `STK-06` 他情報のページ切替 | `SYS-05`,`SYS-30` | `SWR-09`,`SWR-61`,`SWR-62` | `SWA-11` PageManager, `SWD-07` | `UT-04`,`IT-06` |
| `STK-07` タッチ操作（走行中の操作は想定しない） | `SYS-30`-`SYS-32`,`SYS-34`,`SYS-36` | `SWR-62`-`SWR-64`,`SWR-66` | `SWA-07`/`SWD-06` InputDriver | `UT-12`,`IT-06`,`QT-07` |
| `STK-08` オープニング画面 | `SYS-18`,`SYS-19` | `SWR-48` | `SWA-21` SplashPage, `SWD-09` | `QT-06` |
| `STK-09` 12V + CAN 2 本のみ（別途の変換器不要） | `SYS-50`,`SYS-51` | — | `SA-03`（CAN Unit が 12V→5V 変換を兼ねる）,`SA-08`,`SA-09` | `IT-09` |
| `STK-10` 異常を区別・誤表示しない | `SYS-40`-`SYS-43`,`SYS-45` | `SWR-20`-`SWR-23`,`SWR-90`,`SWR-93` | `SWA-04`/`SWD-02` SignalStore | `UT-08`,`UT-09`,`IT-02`,`IT-07` |
| `STK-11` 夜間の眩しさ・輝度調整 | `SYS-20` | `SWR-47` | `SWA-08` DisplayHal | `IT-05`,`QT-09` |
| `STK-12` 丸形・省スペース | `SYS-53` | — | `SA-01` | — （ハード仕様で充足） |
| `STK-13` CAN へフレームを送出しない | `SYS-07` | `SWR-01`,`SWR-1A` | `SWA-01`/`SWD-05` CanDriver, `DEC-04` | `IT-04`,`IT-15`, 静的チェック `S2`/`S3` |
| `STK-14` 設定の保持 | `SYS-20`,`SYS-35` | `SWR-80`-`SWR-82` | `SWA-06`,`SWA-09` | `UT-13`,`IT-05` |
| `STK-04` / `STK-11` / `STK-14` 配布先での変更 | `SYS-01`,`SYS-02`,`SYS-14`,`SYS-20`,`SYS-21` | `SWR-67` | `SWD-14` ユーザー設定 | `UT-24` |
| `CST-01` M5Dial も配布対象 | `SYS-03`,`SYS-22` | `SWR-68` | `SWD-15` M5Dial 版、`SWD-13`、`SWD-14` | `UT-25`,`IT-18` |
| `CST-03` Link G4X の ECU | `SYS-63`,`SYS-64` | `SWR-103`,`SWR-104`,`SWR-105`,`SWR-106` | `lib/link_can/` LinkDecoder、`DOC-14`、`DistanceMeter` | `UT-26`,`UT-28`,`IT-19`,`IT-20` |
| `CST-01` M5Dial で ECU の計算結果を見る | `SYS-65` | `SWR-107`-`SWR-110` | `rusefi_decoder`（UserMux）、`gauge_pages.h`、`AutoPager`、`meter_extra.lua` | `UT-29`,`UT-30`,`IT-21` |
| `STK-15` USB 1 本で更新 | `SYS-54` | — | `DOC-40 §2.4` | `IT-11` |
| `STK-16` 拡張可能な構造 | `SYS-60` | `SWR-60` | `SWD-07` IPage | レビュー（`DOC-41 §3.2`） |
| — （開発効率） | `SYS-61`,`SYS-62` | `SWR-92`,`SWR-100`-`SWR-102` | `SWA-12` Diagnostics | `IT-12`,`IT-13` |

## 2. リスク → 対策要求 → 検証

| リスク | 対策要求 | 設計 | 検証 |
|---|---|---|---|
| `RSK-01` 古い値の表示 | `SYS-40`,`SYS-41` / `SWR-20`-`SWR-22` | `SWD-02 §2.4`（型で強制） | `UT-08`,`IT-02` **絶対ゲート** |
| `RSK-02` 終端抵抗 3 本 | `SYS-52` | `DOC-12 §3.1` | `IT-10` **絶対ゲート** |
| `RSK-03` 高温環境 | `CST-06` / `OPN-04` | 未解決 | `QT-11` |
| `RSK-04` 振動による接触不良 | `SYS-43` | `SWD-05 §5.1` | `IT-07` |
| `RSK-05` 色閾値の不適合 | `SYS-11`,`SWR-65` | `DOC-23 §3.2` | `UT-05`,`QT-01` |
| `RSK-06` 誤送信 | `SYS-07`,`SWR-01`,`SWR-1A` | `DEC-04`, `SWD-05` 契約（送信 API 非実装 + 送信キュー長 0） | `IT-04` **絶対ゲート** + 静的 `S2` |
| `RSK-10` ACK 不返答による ECU バスオフ | `SYS-07`,`SWR-01` | `DEC-04`（NORMAL モード） | `IT-15` **絶対ゲート** + 静的 `S3` |
| `RSK-07` 走行中のタッチ誤操作 | **受容**（対策要求なし。`DOC-11` / `DOC-12 §8.3`） | — | — |
| `RSK-08` rusEFI 仕様変更 | `SYS-62` | `DOC-13 §7` コミット記録 | `IT-13` |
| `RSK-09` EGT 未構成で 0 表示 | `SWR-23` | `SWD-01 §1.2` | `UT-09` |
| `RSK-11` ロードダンプで CAN Unit の DC-DC 破壊 | `OPN-11`（TVS の要否を判断） | 未決定 | `IT-09` |
| `RSK-12` 12PIN `VBus` への外部給電が成立するか未検証 | `OPN-14` | `DOC-12 §3.1` | `IT-09` |
| `RSK-13` USB D−/D+ (GPIO19/20) を CAN に使う | `OPN-13` | `DOC-12 §3.1` | `IT-04`（起動直後を含む）, `IT-15` |
| `RSK-14` RGB パネルの PSRAM 帯域競合による表示の乱れ | `OPN-12` | `DEC-05`, `DOC-12 §7.0` | `IT-16` |

## 3. 後方トレース（検証 → 要求）— 孤立の検出

| 検証 ID | 検証する要求 | 実装先 |
|---|---|---|
| `UT-01` | `SWR-04`,`SWR-05`,`SYS-02` | `test/test_rusefi_can/` |
| `UT-02` | `SWR-07`,`SYS-03` | 同上 |
| `UT-03` | `SWR-08`,`SYS-04` | 同上 |
| `UT-04` | `SWR-09`,`SYS-05` | 同上 |
| `UT-05` | `SWR-27`,`SYS-11` | `test/test_signal_model/` |
| `UT-06` | `SWR-25`,`SYS-14` | 同上 |
| `UT-07` | `SWR-28`,`SYS-16` | 同上 |
| `UT-08` | `SWR-20`-`SWR-22`,`SYS-40`,`SYS-41` | 同上 |
| `UT-09` | `SWR-23`,`SYS-42` | 同上 |
| `UT-10` | `SWR-06` | `test/test_rusefi_can/` |
| `UT-11` | `SWR-24` | `test/test_signal_model/` |
| `UT-12` | `SWR-64` | 同上 |
| `UT-13` | `SWR-80`,`SWR-81` | 同上 |
| `UT-14` | `SWD-02 §2.3` | 同上 |
| `UT-15` | `SWR-26`,`RSK-01`,`DOC-21 §5.1` | 同上 |
| `UT-16` | `SWR-21`,`RSK-01`,`SWD-02 §2.3` | 同上 |
| `UT-17` | `SWD-08`,`DEC-05`,`DEC-08`,`SYS-12` | 同上 |
| `UT-18` | `SWR-100` | 同上 |
| `UT-19` | `SYS-20`,`SWR-46`,`SWR-47` | 同上 |
| `UT-20` | `DEC-10`,`SWR-49` | 同上 |
| `UT-21` | `RSK-01`,`SWR-24`,`SWR-49` | 同上 |
| `UT-22` | `SYS-03`,`SWR-11`,`SWR-29` | `test/test_rusefi_can/` |
| `UT-23` | `SWR-29`,`RSK-01` | `test/test_signal_model/` |
| `UT-24` | `SWR-67` | `test/test_signal_model/` |
| `UT-25` | `SWR-51`,`SWR-68` | `test/test_signal_model/` |
| `UT-26` | `SWR-103`,`SWR-105` | `test/test_link_can/` |
| `UT-27` | `SWR-100` | `test/test_signal_model/` |
| `UT-28` | `SWR-106` | `test/test_signal_model/` |
| `UT-29` | `SWR-107`,`SWR-108` | `test/test_rusefi_can/` |
| `UT-30` | `SWR-109`,`SWR-110` | `test/test_signal_model/` |
| `IT-01`-`IT-15` | `DOC-30 §3` 参照 | 実機手順 |
| `QT-01`-`QT-11` | `DOC-30 §4` 参照 | 実機・実車手順 |

## 4. 未カバー・要注意項目

| 項目 | 状態 | 対応 |
|---|---|---|
| `SYS-44`（ウォッチドッグ） | 単体テスト不可（実機のみ） | `IT-08` で担保 |
| `SYS-53`（寸法） | テストなし | 既製ハード（`SA-01`）の仕様で充足。変更予定がないため検証不要と判断 |
| `SYS-60` / `SWR-60`（拡張性） | 自動検証不可 | `DOC-41 §3.2` のレビュー項目で担保。新ページ追加時に「既存ファイルの変更が 1 行であること」を PR で確認 |
| `STK-12` | テストなし | 上に同じ |
| `RSK-03`（高温） | **対策未決定** | `OPN-04` / `OPN-09`。v1.0 リリース前に判断（対策する / 制約として受容する） |
| `RSK-07`（走行中の誤タッチ） | **受容** | 2026-09-28 判断。対策要求を持たないため検証項目も無い（`DOC-12 §8.3`） |
| `SYS-36`（タッチのみで全機能到達） | — | `QT-07` で担保（`SYS-33` を反転したもの） |
| `OPN-12` / `OPN-13` / `OPN-14` / `OPN-15` | **未解決（`OPN-12` は λ ページで達成、`OPN-15` は暫定決定）** | 480×480 RGB の実描画性能（λ ページは LVGL で平均 39 fps。CAN 受信中・NVS・他ページは未）、CAN の GPIO19/20 割当の実機検証、`VBus` 給電、プラットフォーム選定（pioarduino + `ESP32_Display_Panel` + LVGL 9.2.2 で動作。TWAI の実機動作とサプライチェーン確認が残る）。記録: `test_records/2026-10-02_lcd21_bringup.md`, `test_records/2026-10-02_lcd21_lvgl.md` |

## 5. 更新ルール

- 要求の追加・変更・廃止を行う PR は、**本表の更新を同一 PR に含める**（`DOC-41 §3.2`）。
- 本表で「上位 ID を持たない要求」「検証 ID を持たない要求」が発生した場合、
  それは仕様の漏れか、不要な要求である。どちらかを判断して解消する（`DOC-41 §5` D3）。
- 将来的に、コミットの `Refs:` 行と本表を突き合わせるスクリプト（`tools/check_trace.py`）を
  CI に追加することを検討する（現時点では手動）。
