// SWA-04 / SWD-02: 信号識別子
//
// 本ヘッダは HW 非依存（DEC-06 / SWR-10）。Arduino.h / esp_* / lvgl.h を include しないこと。
// 静的チェック S4 (DOC-41 §3.1) で検査される。
#pragma once

#include <cstddef>
#include <cstdint>

namespace cm {

/// rusEFI から取得する信号の識別子。
/// 追加する場合は必ず COUNT の直前に追加すること（NVS 互換性のため値を詰め替えない）。
enum class SignalId : uint8_t {
    Lambda1 = 0,
    Lambda2,
    Egt1,
    Egt2,
    Rpm,
    IgnitionTiming,
    InjDuty,
    IgnDuty,
    VehicleSpeed,
    Map,
    Clt,
    Iat,
    FuelLevel,
    OilPressure,
    OilTemp,
    FuelTemp,
    BattVolt,
    StatusFlags,
    Gear,
    // SYS-22 / SWR-29（2026-10-05 追加。NVS 互換のため末尾に足す）
    Lambda1Valid,  ///< 0x207 を受けるたびに 1（λ 有効）/ 0（ECU が λ = 0 を送った）。診断用
    WboValid,      ///< rusEFI WBO StandardData の Valid
    WboTempC,      ///< rusEFI WBO のセンサ温度 [°C]
    WboStatus,     ///< rusEFI WBO の状態（rusefi::WboStatus の値）
    WboLambda,     ///< rusEFI WBO の λ。表示に使う（SYS-03 / DEC-11）。Valid = 1 かつ有効範囲のときだけ更新
    // ECU の Lua が BASE+12 で送る追加データ（rusefi_can_spec.h の kOffUserExtra）。M5Dial の複数ページ用
    IdlePosition,    ///< ISCV（アイドル制御弁）のデューティ [%]
    Baro,            ///< 大気圧 [kPa]
    DwellMs,         ///< 点火コイルの通電時間 [ms]
    FuelEcoInstant,  ///< 瞬間燃費 [km/L]
    FuelEcoAvg,      ///< 平均燃費 [km/L]
    InjPulseMs,      ///< 燃料噴射のパルス幅 [ms]（BASE+5 Fueling の fuel_pulse）
    InjTiming,       ///< 燃料噴射のタイミング [deg]（BASE+13。ECU の Lua が送る）
    Tps,             ///< スロットル開度 [%]（2026-11-22 追加。Link G4X の TPS (Main): DOC-14 §3）
    // SWR-107: ECU の Lua が BASE+14（UserMux）で送る ECU の計算結果（DOC-13 §3.9）。補正 % は増減の割合
    FuelUsedL,       ///< 起動からの燃料消費量 [L]
    FuelFlowLph,     ///< 燃料流量 [L/h]
    TargetLambda,    ///< 目標 λ
    Stft,            ///< 短期燃料補正 [%]
    Dfco,            ///< 減速燃料カット中 = 1
    IatFuelCorr,     ///< 吸気温補正 [%]
    CltFuelCorr,     ///< 水温補正 [%]
    BaroFuelCorr,    ///< 大気圧補正 [%]
    AccelEnrichMs,   ///< 加速増量 [ms]
    VePct,           ///< VE [%]
    BaseFuelMg,      ///< 基本燃料量 [mg]
    InjLagMs,        ///< 無効噴射時間 [ms]
    BaseIgnAdv,      ///< 基本点火時期 [deg]
    CltIgnAdj,       ///< 点火の水温補正 [deg]
    KnockRetard,     ///< ノックリタード [deg]
    IdleTargetRpm,   ///< 目標アイドル回転 [rpm]
    IdleIgnAdj,      ///< アイドルの点火補正 [deg]
    AfterStartCorr,  ///< 始動後増量 [%]
    IdleAirAdd,      ///< アクセルを戻したときのアイドル空気の上乗せ（iacByTpsTaper）[%]。画面には出していない
    IatIgnAdj,       ///< 点火の吸気温補正 [deg]
    // SWR-108: WBO DiagData の追加値（DOC-13 §3.10）
    WboEsr,          ///< センサ内部抵抗 [ohm]
    WboHeaterPct,    ///< ヒータ出力 [%]
    COUNT
};

constexpr size_t kSignalCount = static_cast<size_t>(SignalId::COUNT);

/// SignalId を配列添字に変換する。
constexpr size_t idx(SignalId id) {
    return static_cast<size_t>(id);
}

/// `StatusFlags` に詰め込まれるビット位置（DOC-13 §3.6）。
namespace status_bit {
constexpr uint32_t kRevLimit      = 1u << 0;
constexpr uint32_t kMainRelay     = 1u << 1;
constexpr uint32_t kFuelPump      = 1u << 2;
constexpr uint32_t kCheckEngine   = 1u << 3;
constexpr uint32_t kO2Heater      = 1u << 4;
constexpr uint32_t kLambdaProtect = 1u << 5;
constexpr uint32_t kFan1          = 1u << 6;
constexpr uint32_t kFan2          = 1u << 7;
}  // namespace status_bit

}  // namespace cm
