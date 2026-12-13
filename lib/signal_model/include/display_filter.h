// SWR-24 / SWR-49 / RSK-01: 表示用の値の取り出し（HW / LVGL 非依存）
//
// λ ページの全デザイン（リング / 指針式）で共通の判断をここに集める:
//   - SignalStore のスナップショットから λ / EGT を取り出し、鮮度（Fresh / Stale / Lost）を付ける
//   - 表示用の 1 次 IIR（SWR-24: λ 80 ms / EGT 200 ms）を掛ける
//   - Lost になったら LPF の状態を捨て、復帰した最初の値で初期化する（古い値から針が泳いでこない）
// デザインごとに書くと、喪失時の扱い（RSK-01）がデザインによって食い違う危険があるため。
#pragma once

#include <cstdint>

#include "config.h"
#include "lambda_sensor_state.h"
#include "signal_store.h"
#include "units.h"

namespace cm {

struct DisplayValues {
    // λ
    bool hasLambda     = false;  ///< false = Lost。lambda は使ってはならない
    bool lambdaStale   = false;
    float lambda       = 0.0f;  ///< LPF 後
    LambdaZone zone    = LambdaZone::Optimal;
    float ringRatio    = 0.0f;  ///< 0.0-1.0（リング / 針の位置）
    Freshness lambdaFr = Freshness::Lost;
    LambdaSensorInfo sensor{};  ///< SWR-29: λ が無効なときの理由（停止中 / 加熱中 / 故障 / 通信なし）
    // EGT
    bool hasEgt       = false;
    bool egtStale     = false;
    float egtC        = 0.0f;  ///< LPF 後
    EgtLevel egtLevel = EgtLevel::Normal;
    // CLT / IAT
    float cltC        = 0.0f;  ///< クーラント温度
    float iatC        = 0.0f;  ///< 吸気温度
    // Additional sensors
    float matC        = 0.0f;  ///< 吸気温度（Manifold Air Temperature）
    float mapKpa      = 0.0f;  ///< 絶対圧力（Manifold Absolute Pressure）
    float oilPressure = 0.0f;  ///< オイル圧力
    float oilTempC    = 0.0f;  ///< オイル温度
    float iscvDuty    = 0.0f;  ///< ISCV duty cycle (%)
    float battVolt    = 0.0f;  ///< バッテリー電圧
    float tpsPercent  = 0.0f;  ///< スロットル開度 (%)
    float pulseWidth  = 0.0f;  ///< インジェクターパルス幅 (ms)
    float advanceDeg  = 0.0f;  ///< 点火進角 (deg)
    float baroKpa     = 0.0f;  ///< 大気圧 (kPa)
    float oilPressKgfCm2 = 0.0f;  ///< オイル圧力 (kgf/cm2)。M面の表示用（ECU は kPa で送る）
    // Speed
    float speedKmh    = 0.0f;  ///< 速度
    // 各値が Lost でないか（SYS-41 / RSK-01: false のときは値を出さず "--" を出す）
    bool hasClt = false, hasMat = false, hasMap = false, hasOilP = false, hasOilT = false;
    bool hasIscv = false, hasBatt = false, hasTps = false, hasPw = false, hasAdv = false;
    bool hasBaro = false, hasSpeed = false;
};

class DisplayFilter {
public:
    static constexpr float kLambdaTauMs = 80.0f;   ///< SWR-24
    static constexpr float kEgtTauMs    = 200.0f;  ///< SWR-24

    DisplayFilter() {
        m_lpfLambda.configure(kLambdaTauMs);
        m_lpfEgt.configure(kEgtTauMs);
    }

    /// UI の 1 フレームごとに呼ぶ。dt はスナップショットの時刻差から求める。
    DisplayValues update(const Snapshot& snap, const Config& cfg) {
        const uint32_t dtMs = m_hasLast ? snap.takenAtMs - m_lastMs : 0;
        m_lastMs            = snap.takenAtMs;
        m_hasLast           = true;

        DisplayValues v;
        float lambda = 0.0f;
        v.hasLambda  = snap.get(SignalId::WboLambda, lambda);  // SYS-03: λ は WBO。Lost なら false（RSK-01）
        // SWR-29: WBO が Valid = 0 を送ってきたら、2 秒の喪失判定を待たずにその場で無効にする。
        // 待つと、直前の有効な λ が Stale（灰色）で最大 2 秒表示され続ける
        float lambdaValidFlag = 1.0f;
        if (snap.get(SignalId::WboValid, lambdaValidFlag) && lambdaValidFlag < 0.5f) {
            v.hasLambda = false;
        }
        v.sensor      = classifyLambdaSensor(snap);
        v.lambdaFr    = snap.freshnessOf(SignalId::WboLambda);
        v.lambdaStale = (v.lambdaFr == Freshness::Stale);
        if (v.hasLambda) {
            if (!m_lambdaSeeded) {
                m_lpfLambda.reset(lambda);
                m_lambdaSeeded = true;
            }
            v.lambda    = m_lpfLambda.update(lambda, dtMs);
            v.zone      = zoneOf(v.lambda, cfg.zones);
            v.ringRatio = cm::ringRatio(v.lambda, cfg.ringLo, cfg.ringHi);
        } else {
            m_lambdaSeeded = false;
        }

        float egtC = 0.0f;
        v.hasEgt   = snap.get(SignalId::Egt1, egtC);
        v.egtStale = (snap.freshnessOf(SignalId::Egt1) == Freshness::Stale);
        if (v.hasEgt) {
            if (!m_egtSeeded) {
                m_lpfEgt.reset(egtC);
                m_egtSeeded = true;
            }
            v.egtC     = m_lpfEgt.update(egtC, dtMs);
            v.egtLevel = levelOf(v.egtC, cfg.egt);
        } else {
            m_egtSeeded = false;
        }

        v.hasClt   = snap.get(SignalId::Clt, v.cltC);
        snap.get(SignalId::Iat, v.iatC);
        v.hasSpeed = snap.get(SignalId::VehicleSpeed, v.speedKmh);
        v.hasMat   = snap.get(SignalId::Iat, v.matC);  // MAT は IAT と同じ値を使用
        v.hasMap   = snap.get(SignalId::Map, v.mapKpa);
        v.hasOilP  = snap.get(SignalId::OilPressure, v.oilPressure);
        if (v.hasOilP) {
            v.oilPressKgfCm2 = kpaToKgfCm2(v.oilPressure);
        }
        v.hasOilT  = snap.get(SignalId::OilTemp, v.oilTempC);
        v.hasIscv  = snap.get(SignalId::IdlePosition, v.iscvDuty);  // ISCV duty = Idle Position
        v.hasBatt  = snap.get(SignalId::BattVolt, v.battVolt);
        v.hasPw    = snap.get(SignalId::InjPulseMs, v.pulseWidth);
        v.hasAdv   = snap.get(SignalId::IgnitionTiming, v.advanceDeg);
        v.hasTps   = snap.get(SignalId::Tps, v.tpsPercent);  // rusEFI: BASE+2 の tps1（無効なら "--"）
        v.hasBaro  = snap.get(SignalId::Baro, v.baroKpa);

        return v;
    }

private:
    Lpf1 m_lpfLambda;
    Lpf1 m_lpfEgt;
    bool m_lambdaSeeded = false;
    bool m_egtSeeded    = false;
    uint32_t m_lastMs   = 0;
    bool m_hasLast      = false;
};

}  // namespace cm
