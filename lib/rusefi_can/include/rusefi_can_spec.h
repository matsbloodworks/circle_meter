// SWA-03: rusEFI verbose broadcast のフレーム定義とスケーリング定数
//
// 一次情報源:
//   rusefi/firmware/controllers/can/can_verbose.cpp
//   rusefi/firmware/controllers/can/rusEFI_CAN_verbose.dbc
//   参照時点: master (2026-09)
//   ※ rusEFI 側の仕様が変わった場合、本ヘッダと DOC-13 を同時に更新すること (RSK-08)
//
// 仕様の詳細は docs/13_ICD_rusefi_can.md を参照。
// スケーリング値をコード中に直書きしないこと（静的チェック S5 / DOC-41 §3.1）。
#pragma once

#include <cstdint>

namespace cm::rusefi {

// ---------------------------------------------------------------- フレーム
/// verboseCanBaseAddress の既定値。設定で変更可能（SYS-02）。
constexpr uint32_t kDefaultBaseId = 0x200;

/// ベース ID からのオフセット。sendCanVerbose() の送信順に対応する。
enum FrameOffset : uint8_t {
    kOffStatus   = 0,   // BASE+0  警告・フラグ・ギア・積算距離
    kOffSpeeds   = 1,   // BASE+1  RPM・点火時期・デューティ・車速
    kOffPedalTps = 2,   // BASE+2  ペダル・スロットル
    kOffSensors1 = 3,   // BASE+3  MAP・水温・吸気温・燃料残量
    kOffSensors2 = 4,   // BASE+4  油圧・油温・燃温・バッテリ電圧
    kOffFueling  = 5,   // BASE+5  噴射パルス幅（ほかの項目は未使用）
    kOffFueling2 = 6,   // BASE+6  （未使用）
    kOffFueling3 = 7,   // BASE+7  ★ラムダ
    kOffCams     = 8,   // BASE+8  （未使用）
    kOffEgts     = 9,   // BASE+9  ★排気温度
    kOffKnock    = 10,  // BASE+10 （未使用）
    kOffStatus11 = 11,  // BASE+11 （未使用）
    // BASE+12 は rusEFI 本体が送らない ID。ECU の Lua スクリプト（user/ecu_lua/meter_extra.lua）が
    // 追加データを送るのに使う。受信フィルタは BASE+0..BASE+15 を通すので、ドライバの変更は要らない。
    kOffUserExtra  = 12,  // BASE+12 ★燃費・ISCV・大気圧・dwell
    kOffUserExtra2 = 13,  // BASE+13 ★噴射タイミング（BASE+12 に入りきらない分）
    kOffUserMux    = 14,  // BASE+14 ★ECU の計算結果（多重化。SWR-107 / DOC-13 §3.9）
    kOffCount      = 15
};

// ---------------------------------------------------------------- BASE+14 UserMux（Lua が送る。SWR-107）
//   byte0    番号 0..kUserMuxIndexCount-1
//   byte1-2  値 A  int16 LE
//   byte3-4  値 B  int16 LE
//   byte5-6  値 C  int16 LE
//   byte7    識別子 kUserMuxMagic
// 生値 kUserMuxNoValue は「値なし」（ECU の出力名が無い）。ストアへ入れない
constexpr uint8_t kUserMuxMagic       = 0xC3;
constexpr uint8_t kUserMuxOffIndex    = 0;
constexpr uint8_t kUserMuxOffValueA   = 1;
constexpr uint8_t kUserMuxValuesPer   = 3;
constexpr uint8_t kUserMuxIndexCount  = 7;
constexpr int16_t kUserMuxNoValue     = 0x7FFF;
// 係数（DOC-13 §3.9 の表と同じ並び）
constexpr float kMuxFuelUsedScaleL    = 0.01f;
constexpr float kMuxFuelFlowScaleLph  = 0.1f;
constexpr float kMuxLambdaScale       = 0.0001f;
constexpr float kMuxPctScale          = 0.1f;    // 補正 %・VE %
constexpr float kMuxFlagScale         = 1.0f;    // DFCO
constexpr float kMuxMsScale           = 0.01f;   // 加速増量・無効噴射時間
constexpr float kMuxMgScale           = 0.01f;   // 基本燃料量
constexpr float kMuxDegScale          = 0.1f;    // 点火時期・補正
constexpr float kMuxRpmScale          = 1.0f;    // 目標アイドル回転

// ---------------------------------------------------------------- BASE+13 追加データ 2（Lua が送る）
//   byte0-1  噴射タイミング  int16 LE, 0.1 deg/LSB
//   byte2-6  予備（0）
//   byte7    識別子 kUserExtra2Magic
constexpr uint8_t kUserExtra2Magic  = 0xC2;
constexpr float kInjTimingScaleDeg  = 0.1f;

// ---------------------------------------------------------------- BASE+12 追加データ（Lua が送る）
//   byte0-1  瞬間燃費  uint16 LE, 0.1 km/L/LSB
//   byte2-3  平均燃費  uint16 LE, 0.1 km/L/LSB
//   byte4    ISCV デューティ  uint8, 0.5 %/LSB
//   byte5    大気圧    uint8, 0.5 kPa/LSB
//   byte6    dwell     uint8, 0.05 ms/LSB
//   byte7    識別子 kUserExtraMagic（別の機器が同じ ID を使っていたら読まない）
// Lua 側と必ず同じ値にすること。
constexpr uint8_t kUserExtraMagic      = 0xC1;
constexpr uint8_t kUserExtraOffMagic   = 7;
constexpr float kFuelEcoScaleKml       = 0.1f;
constexpr float kIdlePosScalePct       = 0.5f;
constexpr float kBaroScaleKpa          = 0.5f;
constexpr float kDwellScaleMs          = 0.05f;
/// 大気圧として表示できる下限。Lua がセンサを読めないときに送る 0 を捨てる
constexpr float kBaroMinValidKpa       = 50.0f;

/// 全フレーム共通の DLC。これ未満は不正フレームとして破棄する（SWR-06）。
constexpr uint8_t kFrameDlc = 8;

// ---------------------------------------------------------------- スケーリング
// DOC-13 §3 の「係数」「オフセット」に対応。
constexpr float kLambdaScale      = 0.0001f;       // uint16 LE
constexpr float kEgtScaleC        = 5.0f;          // uint8, 5 degC/LSB
constexpr float kTimingScaleDeg   = 0.02f;         // int16 LE
constexpr float kDutyScalePct     = 0.5f;          // uint8
constexpr float kMapScaleKpa      = 1.0f / 30.0f;  // uint16 LE
constexpr float kOilPressScaleKpa = 1.0f / 30.0f;  // uint16 LE
constexpr float kBattScaleV       = 0.001f;        // uint16 LE (mV)
constexpr float kFuelLevelScale   = 0.5f;          // uint8
// BASE+5 Fueling の fuel_pulse: byte4-5、int16 LE、1/300 ms（rusEFI の scaled_ms = PACK_MULT_MS 300）
constexpr uint8_t kFuelingOffPulse = 4;
constexpr float kInjPulseScaleMs   = 1.0f / 300.0f;
constexpr float kTempOffsetC      = -40.0f;        // uint8 の温度はすべて -40 オフセット

// ---------------------------------------------------------------- 妥当性判定
// rusEFI は未構成センサに対して 0 を送る（Sensor::getOrZero）。
// 0 をそのまま表示すると「非常に濃い」「冷えている」と誤読されるため無効値として扱う。
constexpr float kLambdaMinValid = 0.30f;  // RSK-09 / SYS-42
constexpr float kLambdaMaxValid = 5.00f;
constexpr float kEgtMinValidC   = 1.0f;     // 0 degC は無効（EGT1 未構成）
constexpr float kEgtMaxValidC   = 1275.0f;  // uint8 * 5 の上限

// ---------------------------------------------------------------- 小ヘルパ
/// リトルエンディアンの uint16 を取り出す。
// ---- rusEFI WBO（ワイドバンドコントローラ）のフレーム（DOC-13 §2.1 / §3.7、SWR-11）
// 一次情報: rusefi/wideband の for_rusefi/wideband_can.h（コミット ca2adce4）
constexpr uint32_t kWboDataBaseId = 0x190;  ///< StandardData = 0x190 + 2n、DiagData = 0x191 + 2n
constexpr uint8_t kWboVersion     = 0xA0;   ///< RUSEFI_WIDEBAND_VERSION。異なる版のフレームは捨てる
constexpr float kWboTempScaleC    = 1.0f;   ///< TemperatureC: uint16 LE, 1 degC/LSB
constexpr uint8_t kWboOffVersion  = 0;      ///< StandardData の Version
constexpr uint8_t kWboOffValid    = 1;      ///< StandardData の Valid
constexpr uint8_t kWboOffLambda   = 2;      ///< StandardData の Lambda（uint16 LE, kLambdaScale）
constexpr uint8_t kWboOffTempC    = 4;      ///< StandardData の TemperatureC
constexpr uint8_t kWboOffStatus   = 5;      ///< DiagData の Status
constexpr uint8_t kWboOffEsr      = 0;      ///< DiagData の Esr（uint16 LE, 1 ohm/LSB。SWR-108）
constexpr uint8_t kWboOffHeater   = 6;      ///< DiagData の HeaterDuty（uint8, 1/255）
constexpr float kWboEsrScaleOhm   = 1.0f;
constexpr float kWboHeaterScalePct = 100.0f / 255.0f;

/// rusEFI WBO の状態（wbo::Status と同じ値）
enum class WboStatus : uint8_t {
    Preheat           = 0,  ///< 加熱許可待ち
    Warmup            = 1,  ///< 加熱中
    RunningClosedLoop = 2,  ///< 正常
    SensorDidntHeat   = 3,
    SensorOverheat    = 4,
    SensorUnderheat   = 5,
};

constexpr uint16_t le16(const uint8_t* d, uint8_t off) {
    return static_cast<uint16_t>(d[off]) | static_cast<uint16_t>(static_cast<uint16_t>(d[off + 1]) << 8);
}

/// リトルエンディアンの int16 を取り出す。
constexpr int16_t le16s(const uint8_t* d, uint8_t off) {
    return static_cast<int16_t>(le16(d, off));
}

}  // namespace cm::rusefi
