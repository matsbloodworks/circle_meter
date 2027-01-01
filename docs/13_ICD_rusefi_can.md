# 13. インタフェース制御文書 — rusEFI CAN (ICD)

| 項目 | 内容 |
|---|---|
| 文書ID | `DOC-13` |
| プロセス | SYS.3（外部インタフェース定義） |
| 版 | 0.1 (Draft) |
| 最終更新 | 2026-11-23 |
| 一次情報源 | rusEFI `firmware/controllers/can/can_verbose.cpp` および `rusEFI_CAN_verbose.dbc`（master, 2026-09 時点） |

---

## 1. 物理層・データリンク層

| 項目 | 値 | 備考 |
|---|---|---|
| 規格 | ISO 11898-2 High-Speed CAN | |
| ビットレート | **500 kbps**（既定） | rusEFI `canBaudRate` と一致させること。**車両ごとに違う**: uaEFI 単独の車両は 500 kbps、作者の車両（NA8。MoTeC 併用）は **1 Mbps**（2026-10-05 実測）。設定メニュー（`SWR-65`）ができるまではビルド環境で選ぶ（`lcd21` = 500 kbps / `lcd21_1m` = 1 Mbps）。不一致だとメータは何も受信できず、受信エラーカウンタが 128（error passive）で止まる |
| ID 形式 | **11 bit 標準 ID**（既定） | rusEFI の `rusefiVerbose29b` を有効にすると 29 bit 拡張 ID になる。本機は両対応とし設定で切替 |
| 全フレーム DLC | 8 バイト固定 | |
| バイトオーダ | **リトルエンディアン (Intel)** | DBC の `@1` 指定 |
| 終端抵抗 | 車両側で 2 本済み。**本機は追加しない** | `SYS-52`, `RSK-02` |
| 本機の送信 | **なし**（Listen Only） | `SYS-07` |

## 2. フレーム一覧（verbose broadcast）

ベース ID は rusEFI の `verboseCanBaseAddress`。**既定 `0x200` (512)**。

| オフセット | ID (既定) | 名称 | 本機での用途 | 優先度 |
|---|---|---|---|---|
| BASE+0 | `0x200` | Status | 状態フラグ・ギア・積算距離 | 副 |
| BASE+1 | `0x201` | Speeds | RPM・点火時期・噴射/点火デューティ・車速 | 副 |
| BASE+2 | `0x202` | PedalAndTps | ペダル・スロットル開度 | 副 |
| BASE+3 | `0x203` | Sensors1 | MAP・水温・吸気温・燃料残量 | 副 |
| BASE+4 | `0x204` | Sensors2 | 油圧・油温・燃温・バッテリ電圧 | 副 |
| BASE+5 | `0x205` | Fueling | 空気量・噴射時間・ノックカウント | 未使用 |
| BASE+6 | `0x206` | Fueling2 | 燃料消費・燃料補正 | 未使用 |
| BASE+7 | `0x207` | Fueling3 | λ1 | **診断用**（2026-10-05 以降、λ の表示は WBO の `0x190`。`SYS-03`） |
| BASE+8 | `0x208` | Cams | VVT 位置 | 未使用（NA ロードスターは非搭載） |
| **BASE+9** | **`0x209`** | **Egts** | **EGT1（主表示）** | **★ Must** |
| BASE+10 | `0x20A` | PerCylinderKnock | 気筒別ノック | 未使用 |
| BASE+11 | `0x20B` | Status11 | ブレーキペダル | 未使用 |
| BASE+12 | `0x20C` | UserExtra（**ECU の Lua が送る**） | 燃費・ISCV・大気圧・dwell（§3.8） | 副（M5Dial） |
| BASE+13 | `0x20D` | UserExtra2（**ECU の Lua が送る**） | 噴射タイミング（§3.8） | 副（M5Dial） |
| BASE+14 | `0x20E` | UserMux（**ECU の Lua が送る**） | ECU の計算結果（補正量・目標値など。§3.9） | 副（M5Dial。`SWR-107`） |

### 2.1 ワイドバンドコントローラ（rusEFI WBO）のフレーム

rusEFI の ECU とは別に、**ワイドバンドコントローラ（rusEFI WBO）自身が**同じ CAN バスへ送るフレーム。
uaEFI の基板に内蔵されている WBO もこの形式で送る（外部バスに出ているかは `OPN-19`）。
**λ の表示（`SYS-03`）と、λ センサのウォームアップ・故障の表示（`SYS-22`）に使う**。ECU と同一の CAN バスに載せる。

| ID | 名前 | 内容 | 周期 |
|---|---|---|---|
| **`0x190 + 2n`** | **StandardData** | 版数・λ 有効フラグ・**λ（主表示・★ Must）**・センサ温度 | 10 ms |
| `0x191 + 2n` | DiagData | 内部抵抗・ネルンスト電圧・ポンプ出力・**状態**・ヒータ出力 | 10 ms |

`n` は WBO の CAN インデックス（既定 0。WBO 側の `CanIndexOffset` + チャンネル番号）。**標準 11 bit ID**。
一次情報: `rusefi/wideband` の `for_rusefi/wideband_can.h` と `firmware/can.cpp`（コミット `ca2adce4`、2026-04-10）。

## 3. 主要フレーム詳細

### 3.1 `0x207` Fueling3 — λ（主表示・必須）

| 信号 | バイト | ビット | 型 | 係数 | オフセット | 単位 | 範囲 |
|---|---|---|---|---|---|---|---|
| **Lam1** | 0–1 | 0\|16 | uint16 LE | **0.0001** | 0 | λ | 0 – 6.5535 |
| Lam2 | 2–3 | 16\|16 | uint16 LE | 0.0001 | 0 | λ | — |
| FpLow | 4–5 | 32\|16 | uint16 LE | 1/30 | 0 | kPa | — |
| FpHigh | 6–7 | 48\|16 | uint16 LE | 0.1 | 0 | bar | — |

```
λ = (uint16)(data[0] | (data[1] << 8)) × 0.0001
```

**無効値の扱い**: rusEFI は `Sensor::getOrZero()` を用いるため、センサ未構成・未ウォームアップ時は **0** が送られる。
`λ < 0.30` を無効値として扱い、表示を `--` とする（`SYS-42`）。実用上 λ が 0.30 を下回ることはない。

### 3.1.1 λ が無効なときの値

rusEFI は `0x207` の λ に `Sensor::getOrZero(SensorType::Lambda1)` を入れる（`can_verbose.cpp`）。
センサが無効のとき（ウォームアップ中・未構成・故障）は **λ = 0** が送られ、理由は区別されない。
本機は λ = 0 のフレームを「**λ が無効であることを ECU が伝えている**」と扱う（`SWR-29`）。
フレームが届いていない（`NO SIGNAL`）こととは区別する。

### 3.2 `0x209` Egts — 排気温度（主表示・必須）

| 信号 | バイト | ビット | 型 | 係数 | 単位 | 範囲 |
|---|---|---|---|---|---|---|
| **Egt1** | 0 | 0\|8 | uint8 | **5** | °C | 0 – 1275 |
| Egt2 | 1 | 8\|8 | uint8 | 5 | °C | 0 – 1275 |
| Egt3–Egt8 | 2–7 | — | uint8 | 5 | °C | **rusEFI 本体は現状 Egt1/Egt2 のみ送信。3–8 は常に 0** |

```
EGT[°C] = data[0] × 5
```

**分解能に関する注意**: 5 °C/LSB であるため、表示上の最小変化幅は 5 °C になる。
これを滑らかに見せるため、表示側で 1 次ローパス（時定数 200 ms）を掛ける（`SWR-24`）。

**無効値の扱い**: 未構成時は 0 が送られる。`EGT ≤ 0` を無効として `--` 表示（`RSK-09`）。

### 3.3 `0x201` Speeds — 副表示

| 信号 | バイト | ビット | 型 | 係数 | オフセット | 単位 |
|---|---|---|---|---|---|---|
| RPM | 0–1 | 0\|16 | uint16 LE | 1 | 0 | rpm |
| IgnitionTiming | 2–3 | 16\|16 | **int16 LE** | 0.02 | 0 | deg |
| InjDuty | 4 | 32\|8 | uint8 | 0.5 | 0 | % |
| IgnDuty | 5 | 40\|8 | uint8 | 0.5 | 0 | % |
| VehicleSpeed | 6 | 48\|8 | uint8 | 1 | 0 | km/h |
| FlexPct | 7 | 56\|8 | uint8 | 1 | 0 | % |

### 3.4 `0x203` Sensors1 — 副表示

| 信号 | バイト | ビット | 型 | 係数 | オフセット | 単位 |
|---|---|---|---|---|---|---|
| MAP | 0–1 | 0\|16 | uint16 LE | 1/30 | 0 | kPa |
| CoolantTemp | 2 | 16\|8 | uint8 | 1 | **−40** | °C |
| IntakeTemp | 3 | 24\|8 | uint8 | 1 | **−40** | °C |
| AUX1Temp | 4 | 32\|8 | uint8 | 1 | −40 | °C |
| AUX2Temp | 5 | 40\|8 | uint8 | 1 | −40 | °C |
| MCUTemp | 6 | 48\|8 | uint8 | 1 | −40 | °C |
| FuelLevel | 7 | 56\|8 | uint8 | 0.5 | 0 | % |

### 3.5 `0x204` Sensors2 — 副表示

| 信号 | バイト | ビット | 型 | 係数 | オフセット | 単位 |
|---|---|---|---|---|---|---|
| (予約) | 0–1 | — | — | — | — | 未使用 |
| OilPress | 2–3 | 16\|16 | uint16 LE | 1/30 | 0 | kPa |
| OilTemperature | 4 | 32\|8 | uint8 | 1 | −40 | °C |
| FuelTemperature | 5 | 40\|8 | uint8 | 1 | −40 | °C |
| BattVolt | 6–7 | 48\|16 | uint16 LE | 0.001 | 0 | V |

### 3.6 `0x200` Status — 副表示・警告灯

| 信号 | バイト | ビット位置 | 型 | 意味 |
|---|---|---|---|---|
| WarningCounter | 0–1 | 0\|16 | uint16 LE | 起動後の警告累計 |
| LastError | 2–3 | 16\|16 | uint16 LE | 最終エラーコード |
| RevLimAct | 4 | bit 0 | bool | レブリミッタ作動 |
| MainRelayAct | 4 | bit 1 | bool | メインリレー |
| FuelPumpAct | 4 | bit 2 | bool | 燃料ポンプ |
| CELAct | 4 | bit 3 | bool | **チェックエンジン灯** |
| EGOHeatAct | 4 | bit 4 | bool | O2 ヒータ許可。`heaterControlEnabled = forceO2Heating \|\| エンジン回転中`（`engine.cpp`）。**λ が無効のとき、ON なら加熱中、OFF ならセンサ停止中と判定する**（`SWR-29`） |
| LambdaProtectAct | 4 | bit 5 | bool | **λ プロテクト作動** |
| Fan | 4 | bit 6 | bool | ファン 1 |
| Fan2 | 4 | bit 7 | bool | ファン 2 |
| CurrentGear | 5 | 40\|8 | uint8 | 検出ギア |
| DistanceTraveled | 6–7 | 48\|16 | uint16 LE | 0.1 km 単位 |

### 3.7 `0x190 + 2n` / `0x191 + 2n` — rusEFI WBO（`SYS-22`）

**StandardData（`0x190 + 2n`、DLC 8）**

| 信号 | バイト | 型 | スケール | 単位 | 意味 |
|---|---|---|---|---|---|
| Version | 0 | uint8 | — | — | プロトコル版数。**`0xA0` 以外のフレームは捨てる**（形式が変わっている可能性があるため） |
| Valid | 1 | uint8 | — | — | 1 = λ 有効（ヒータが閉ループ、かつネルンスト電圧が目標 ±0.1 V、かつ λ > 0.6） |
| **Lambda** | 2–3 | uint16 LE | **0.0001** | λ | **主表示**（Valid = 1 のときだけ採用。無効なら 0） |
| TemperatureC | 4–5 | uint16 LE | 1 | °C | **センサ温度**（内部抵抗からの推定） |
| （予約） | 6–7 | — | — | — | — |

**DiagData（`0x191 + 2n`、DLC 8）**

| 信号 | バイト | 型 | スケール | 単位 | 意味 |
|---|---|---|---|---|---|
| Esr | 0–1 | uint16 LE | 1 | Ω | センサ内部抵抗 |
| NernstDc | 2–3 | uint16 LE | 0.001 | V | ネルンストセル電圧 |
| PumpDuty | 4 | uint8 | 1/255 | — | ポンプ電流の出力 |
| **Status** | 5 | uint8 | — | — | **0 = Preheat（加熱許可待ち）/ 1 = Warmup（加熱中）/ 2 = RunningClosedLoop（正常）/ 3 = SensorDidntHeat（加熱しない）/ 4 = SensorOverheat（過熱）/ 5 = SensorUnderheat（温度不足）** |
| HeaterDuty | 6 | uint8 | 1/255 | — | ヒータ出力 |
| （予約） | 7 | — | — | — | — |

WBO は目標温度（センサ種別ごとの設定。LSU 4.9 で 780 °C 前後）の 30 °C 手前で `Warmup` から `RunningClosedLoop` に移る。
**目標温度は CAN では送られない**ため、本機はウォームアップの進み具合ではなく現在の温度を表示する。

### 3.8 `0x20C` / `0x20D` — ECU の Lua が送る追加データ

rusEFI 本体は送らない ID。ECU の Lua スクリプト（`user/ecu_lua/meter_extra.lua`）が `txCan()` で送る。
**byte7 の識別子が一致しないフレームは読まない**（同じ ID を別の機器が使っていても誤読しない）。

| ID | バイト | 内容 | 型・係数 |
|---|---|---|---|
| `0x20C` | 0–1 | 瞬間燃費 | uint16 LE、0.1 km/L |
| | 2–3 | 平均燃費 | uint16 LE、0.1 km/L |
| | 4 | ISCV デューティ | uint8、0.5 % |
| | 5 | 大気圧（0 = 読めない。50 kPa 未満は捨てる） | uint8、0.5 kPa |
| | 6 | dwell | uint8、0.05 ms |
| | 7 | 識別子 `0xC1` | — |
| `0x20D` | 0–1 | 噴射タイミング | int16 LE、0.1 deg |
| | 2 | ノックカウントの下位 8 ビット（2.1 インチ用） | uint8 |
| | 3 | ノックリタード（2.1 インチ用） | uint8、0.1 deg |
| | 4 | 有効フラグ。bit0: byte2、bit1: byte3、bit2: byte5 が有効 | ビット |
| | 5 | 油温。Aux Linear 1 で読んだ値（2.1 インチ用） | uint8、1 °C、オフセット −40 |
| | 6 | 予備（0） | — |
| | 7 | 識別子 `0xC2` | — |

### 3.9 `0x20E` UserMux — ECU の計算結果（`SWR-107`）

M5Dial のページ（`DOC-23 §8.3`）に出す、**ECU が計算した補正量・目標値・マップの参照値**を送る多重化フレーム。
1 つの ID で番号（byte0）ごとに 3 つの値を運ぶ（CAN ID を使い切らず、値を足すときは番号を増やせばよい）。
Lua は全番号を毎周期（既定 10 Hz）送る。

| バイト | 内容 |
|---|---|
| 0 | 番号（0–6） |
| 1–2 | 値 A（int16 LE） |
| 3–4 | 値 B（int16 LE） |
| 5–6 | 値 C（int16 LE） |
| 7 | 識別子 `0xC3` |

**生値 `0x7FFF`（32767）は「値なし」**。ECU の出力名が見つからない・読めないとき Lua はこれを送り、
本機はその信号を更新しない（鮮度が落ちて `--` になる。古い値も作った値も出さない: `RSK-01`）。
番号が 7 以上、識別子が違う、DLC が 8 未満のフレームは捨てる。

「補正 %」は**増減の割合**（ECU の補正係数 × 100 − 100。`+5.0` は 5 % 増量）。

| 番号 | 値 A | 値 B | 値 C |
|---|---|---|---|
| 0 | 起動からの燃料消費量（0.01 L） | 燃料流量（0.1 L/h） | 目標 λ（0.0001） |
| 1 | STFT（短期燃料補正、0.1 %） | DFCO（減速燃料カット中 = 1） | 吸気温補正（0.1 %） |
| 2 | 水温補正（0.1 %） | 大気圧補正（0.1 %） | 加速増量（0.01 ms） |
| 3 | VE（0.1 %） | 基本燃料量（0.01 mg） | 無効噴射時間（0.01 ms） |
| 4 | 基本点火時期（0.1 deg） | 点火の水温補正（0.1 deg） | ノックリタード（0.1 deg） |
| 5 | 目標アイドル回転（1 rpm） | アイドルの点火補正（0.1 deg） | （予約。`0x7FFF`） |
| 6 | 始動後増量（0.1 %） | 始動後のアイドル空気の上乗せ（0.1 %） | 点火の吸気温補正（0.1 deg） |

**ECU の出力名（Lua の `getOutput()` に渡す名前）は rusEFI の版で違う**ため、Lua は候補を順に試し、最初に値が返った名前を使う。
実車の版で全項目が取れるかは未確認（`OPN-24`）。

本機の受信フィルタは `BASE+0`〜`BASE+15` を通すので、`0x20E` のためにドライバを変える必要はない。

### 3.10 WBO DiagData のうち M5Dial の WBO ページで使う値（`SWR-108`）

`0x191 + 2n` の **Esr**（byte0–1、uint16 LE、1 Ω）と **HeaterDuty**（byte6、uint8、1/255 → %）も取り出す（§3.7 の表）。
Status と同じく Version を持たないフレームなので、Status が 0–5 のときだけ受理する。

## 4. タイミング

| 項目 | 値 | 根拠 |
|---|---|---|
| verbose broadcast 周期 | rusEFI `canSleepPeriodMs` の設定値。実効周期は 5/10/20/50/100/200/250/500/1000 ms のいずれかに丸められる | `can_tx.cpp: roundTxPeriodToCycle()` |
| 想定周期 | **50 ms (20 Hz)** | rusEFI の一般的な既定値。`OPN-03` で実設定を確認 |
| 1 周期あたりの送信フレーム数 | 12 フレーム（BASE+0 〜 BASE+11） | `sendCanVerbose()` |
| バス占有率（概算） | 12 frames × (約 108 bit + スタッフ) ÷ 50 ms ÷ 500 kbps ≒ **5.2 %** | — |
| WBO の送信周期 | **10 ms**（2 フレーム / チャンネル） | `wideband_can.h: WBO_TX_PERIOD_MS` |
| WBO の分のバス占有率（概算） | 2 frames × 約 130 bit ÷ 10 ms ÷ 500 kbps ≒ **5.2 %**（1 チャンネル） | — |
| 鮮度切れ判定 | **500 ms**（想定周期の 10 倍） | `SYS-40` |
| 信号喪失判定 | **2000 ms** | `SYS-41` |

> **注意**: シリアル over CAN 使用時は rusEFI 側で周期が 5 倍に伸びる（`pauseCANdueToSerial`）。
> TunerStudio を CAN 経由で接続している場合、周期は最大 250 ms 相当まで劣化しうる。
> 鮮度切れ判定 500 ms はこの条件では誤検出する可能性があるため、
> ベンチ試験で確認し必要なら閾値を調整する（`IT-02`）。

## 5. ECU 側の前提設定（車両で確認すべき項目）

| rusEFI 設定 | 必要な値 | 確認方法 |
|---|---|---|
| `enableVerboseCanTx` | **true** | TunerStudio → CAN bus 設定 |
| `canWriteEnabled` | **true** | 同上 |
| `verboseCanBaseAddress` | 0x200（既定）または本機と一致する値 | 同上 |
| `rusefiVerbose29b` | false（11 bit 推奨） | 同上 |
| `canBaudRate` | 500 kbps | 同上 |
| `canBroadcastUseChannel` | 本機を接続するチャンネル | 同上 |
| `Lambda1` センサ | ワイドバンドコントローラから構成済み | TunerStudio ゲージで値が出ること |
| `EGT1` センサ | EGT アンプ（MAX31855 / CAN-EGT 等）から構成済み | 同上 |
| WBO の CAN インデックス | **0**（`0x190` / `0x191`）。uaEFI 内蔵の WBO を前提 | WBO のフレームがバスに出ていること（`OPN-19`） |

## 6. 代替インタフェース（フォールバック）

verbose broadcast が使えない場合の代替として、rusEFI は OBD-II 応答（要求 `0x7DF`、応答 `0x7E8`）にも対応する。
ただし **λ と EGT は標準 PID に存在しない**ため本件の Must 要求を満たせない。
よって本機は verbose broadcast のみを実装し、OBD-II は採用しない。

## 7. 変更管理

rusEFI 側の CAN 仕様が変更された場合、本 ICD と `lib/rusefi_can/` のデコーダを同時に更新する。
参照した rusEFI のコミットハッシュを `lib/rusefi_can/include/rusefi_can_spec.h` の冒頭コメントに記録し、
互換性の追跡点とする（`RSK-08`）。
