// M5Dial のページ巡回と自動表示（SYS-65 / SWR-109 / SWR-110 / DOC-23 §8.4）
//
// HW 非依存（DEC-06）。時刻と信号を受け取り、いま出すページを決めるだけ。
// 描画とダイヤルの読み取りは src/main.cpp が行う。
#pragma once

#include <cstddef>
#include <cstdint>

#include "gauge_pages.h"
#include "signal_store.h"

namespace cm {

/// 自動表示のしきい値（DOC-23 §8.4 の既定値。HEAT の値は user_config.h で変えられる）
struct AutoPagerConfig {
    float runningRpm         = 400.0f;   ///< これ以上でエンジン回転中
    uint32_t startShowMs     = 60000;    ///< 始動から START を出す時間
    uint32_t lambdaInvalidMs = 10000;    ///< λ がこれだけ無効なら WBO
    uint32_t lambdaValidMs   = 10000;    ///< λ がこれだけ有効なら WBO を終える
    float heatIatOnC         = 50.0f;
    float heatIatOffC        = 45.0f;
    float heatCltOnC         = 100.0f;
    float heatCltOffC        = 97.0f;
    uint32_t heatTempDelayMs = 10000;    ///< 吸気温・水温がしきい値を超えてから
    uint32_t heatFanMs       = 180000;   ///< ファンが回りっぱなしの時間
    float heatBattOnV        = 12.5f;
    float heatBattOffV       = 12.8f;
    uint32_t heatBattDelayMs = 5000;
    uint32_t heatHoldMs      = 30000;    ///< 全項目が平常に戻ってから HEAT を終えるまで
};

/// 判定に使う信号（Snapshot から作る。値の無い項目は has* = false）
struct AutoPagerInput {
    bool hasRpm = false;
    float rpm   = 0.0f;
    bool hasIat = false;
    float iatC  = 0.0f;
    bool hasClt = false;
    float cltC  = 0.0f;
    bool hasBatt = false;
    float battV  = 0.0f;
    bool fanOn   = false;
    bool hasWboStatus = false;
    uint8_t wboStatus = 0;
    bool lambdaValid  = false;  ///< 表示用の λ（WboLambda）が Fresh
};

/// Snapshot から判定用の入力を作る
AutoPagerInput autoPagerInputFrom(const Snapshot& snap);

/// 「しきい値を超えた状態が一定時間続いたら立ち、戻る値を下回ったら下りる」旗
class DelayLatch {
public:
    /// @param onCond  立てる条件（続いた時間を数える）
    /// @param offCond 下ろす条件（すぐ下ろす）
    void update(bool onCond, bool offCond, uint32_t delayMs, uint32_t nowMs);
    bool active() const { return m_active; }
    void reset() { m_active = m_counting = false; }

private:
    bool m_active   = false;
    bool m_counting = false;
    uint32_t m_sinceMs = 0;
};

class AutoPager {
public:
    explicit AutoPager(const AutoPagerConfig& cfg = AutoPagerConfig{}) : m_cfg(cfg) {}

    /// 毎フレーム呼ぶ。条件を評価して出すページを決め直す
    void update(uint32_t nowMs, const AutoPagerInput& in);

    /// ダイヤルを回した（clicks は負でもよい）。成立中の自動表示を取り消し、巡回のページを進める
    void onDial(int clicks);

    /// いま出すページ
    PageId page() const { return m_shown; }
    /// 自動表示のページを出しているか
    bool autoShown() const { return m_shown != m_manual; }
    /// 一度 HEAT が自動で出たか（以後は巡回に入る）
    bool heatUnlocked() const { return m_heatUnlocked; }

    /// エンジン回転中か、と始動からの時間（回転中だけ有効）
    bool running() const { return m_running; }
    uint32_t sinceStartMs(uint32_t nowMs) const { return nowMs - m_startMs; }

    /// 巡回のページの並び。out に入れて数を返す（out は kPageCount 個あればよい）
    size_t rotation(PageId* out, size_t cap) const;
    /// page が巡回の何番目か。入っていなければ -1
    int rotationIndex(PageId page) const;

private:
    void select();
    bool heatAny() const { return m_heatIat.active() || m_heatClt.active() || m_heatFan.active() || m_heatBatt.active(); }

    AutoPagerConfig m_cfg;
    PageId m_manual = PageId::FuelUse;  ///< ダイヤルで選んだページ（自動表示が終わったら戻る先）
    PageId m_shown  = PageId::FuelUse;

    // 始動
    bool m_running         = false;
    uint32_t m_startMs     = 0;
    bool m_startActive     = false;
    bool m_startCancelled  = false;

    // WBO
    bool m_wboFault          = false;
    bool m_wboFaultSuppressed = false;
    bool m_wboInvalid        = false;  ///< λ 無効が続いた（有効が続くまで立ったまま）
    bool m_wboInvalidSuppressed = false;
    bool m_lambdaCounting    = false;  ///< m_lambdaSinceMs が数えている状態（無効または有効）
    bool m_lambdaCountValid  = false;
    uint32_t m_lambdaSinceMs = 0;

    // HEAT
    DelayLatch m_heatIat, m_heatClt, m_heatFan, m_heatBatt;
    bool m_heatActive      = false;
    bool m_heatSuppressed  = false;
    bool m_heatUnlocked    = false;
    uint32_t m_heatNormalSinceMs = 0;
};

}  // namespace cm
