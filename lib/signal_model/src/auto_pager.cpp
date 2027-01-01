// SWR-109 / SWR-110 実装（DOC-23 §8.4）
#include "auto_pager.h"

#include "lambda_sensor_state.h"

namespace cm {
namespace {

// rusEFI WBO の状態（rusefi::WboStatus と同じ値。ドメイン層から rusefi_can に依存しないよう値で持つ）
constexpr uint8_t kWboPreheat     = 0;
constexpr uint8_t kWboWarmup      = 1;
constexpr uint8_t kWboFaultFirst  = 3;  // SensorDidntHeat
constexpr uint8_t kWboFaultLast   = 5;  // SensorUnderheat

constexpr PageId kRotationBase[] = {PageId::FuelUse,  PageId::ClosedLoop, PageId::Corr,
                                    PageId::FuelCalc, PageId::IgnCalc,    PageId::IdleCtrl};

}  // namespace

AutoPagerInput autoPagerInputFrom(const Snapshot& snap) {
    AutoPagerInput in;
    in.hasRpm  = snap.get(SignalId::Rpm, in.rpm);
    in.hasIat  = snap.get(SignalId::Iat, in.iatC);
    in.hasClt  = snap.get(SignalId::Clt, in.cltC);
    in.hasBatt = snap.get(SignalId::BattVolt, in.battV);
    float flags = 0.0f;
    in.fanOn    = snap.get(SignalId::StatusFlags, flags) && (static_cast<uint32_t>(flags) & status_bit::kFan1);
    float status    = 0.0f;
    in.hasWboStatus = effectiveWboStatus(snap, status);
    in.wboStatus    = static_cast<uint8_t>(status + 0.5f);
    // WboLambda は Valid のときだけ更新される。Fresh でなければ λ は無効とみなす
    in.lambdaValid = snap.freshnessOf(SignalId::WboLambda) == Freshness::Fresh;
    return in;
}

void DelayLatch::update(bool onCond, bool offCond, uint32_t delayMs, uint32_t nowMs) {
    if (m_active) {
        if (offCond) {
            m_active = m_counting = false;
        }
        return;
    }
    if (!onCond) {
        m_counting = false;  // 途切れたら数え直す
        return;
    }
    if (!m_counting) {
        m_counting = true;
        m_sinceMs  = nowMs;
    }
    if (nowMs - m_sinceMs >= delayMs) {
        m_active   = true;
        m_counting = false;
    }
}

void AutoPager::update(uint32_t nowMs, const AutoPagerInput& in) {
    // ---- 始動（回転数が runningRpm 未満から以上になった時点。起動時に回っていればそこを始動とみなす）
    const bool running = in.hasRpm && in.rpm >= m_cfg.runningRpm;
    if (running && !m_running) {
        m_startMs        = nowMs;
        m_startCancelled = false;  // 取り消しは次の始動まで
    }
    m_running     = running;
    m_startActive = running && !m_startCancelled && (nowMs - m_startMs < m_cfg.startShowMs);

    // ---- WBO の故障
    m_wboFault = in.hasWboStatus && in.wboStatus >= kWboFaultFirst && in.wboStatus <= kWboFaultLast;
    if (!m_wboFault) {
        m_wboFaultSuppressed = false;
    }

    // ---- λ の無効が続く（加熱中は数えない。エンジン停止で終える）
    const bool heating = in.hasWboStatus && (in.wboStatus == kWboPreheat || in.wboStatus == kWboWarmup);
    if (!running) {
        m_wboInvalid     = false;
        m_lambdaCounting = false;
    } else if (!in.lambdaValid) {
        if (heating) {
            m_lambdaCounting = false;
        } else {
            if (!m_lambdaCounting || m_lambdaCountValid) {
                m_lambdaCounting   = true;
                m_lambdaCountValid = false;
                m_lambdaSinceMs    = nowMs;
            }
            if (nowMs - m_lambdaSinceMs >= m_cfg.lambdaInvalidMs) {
                m_wboInvalid = true;
            }
        }
    } else {
        if (!m_lambdaCounting || !m_lambdaCountValid) {
            m_lambdaCounting   = true;
            m_lambdaCountValid = true;
            m_lambdaSinceMs    = nowMs;
        }
        if (nowMs - m_lambdaSinceMs >= m_cfg.lambdaValidMs) {
            m_wboInvalid = false;
        }
    }
    if (!m_wboInvalid) {
        m_wboInvalidSuppressed = false;
    }

    // ---- HEAT（出る値と戻る値を離す）
    m_heatIat.update(in.hasIat && in.iatC >= m_cfg.heatIatOnC, !in.hasIat || in.iatC < m_cfg.heatIatOffC,
                     m_cfg.heatTempDelayMs, nowMs);
    m_heatClt.update(in.hasClt && in.cltC >= m_cfg.heatCltOnC, !in.hasClt || in.cltC < m_cfg.heatCltOffC,
                     m_cfg.heatTempDelayMs, nowMs);
    m_heatFan.update(in.fanOn, !in.fanOn, m_cfg.heatFanMs, nowMs);
    m_heatBatt.update(running && in.hasBatt && in.battV < m_cfg.heatBattOnV,
                      !running || !in.hasBatt || in.battV > m_cfg.heatBattOffV, m_cfg.heatBattDelayMs, nowMs);
    if (heatAny()) {
        m_heatActive        = true;
        m_heatNormalSinceMs = nowMs;
    } else if (m_heatActive && nowMs - m_heatNormalSinceMs >= m_cfg.heatHoldMs) {
        m_heatActive = false;
    }
    // 取り消しは、HEAT が一度終わる（平常に戻って保持時間が過ぎる）まで続ける。
    // 平常に戻った瞬間に解くと、保持時間の間に HEAT がまた出てしまう
    if (!m_heatActive) {
        m_heatSuppressed = false;
    }

    select();
}

void AutoPager::select() {
    // 優先順位: WBO 故障 > START > λ 無効の WBO > HEAT（DOC-23 §8.4）
    if (m_wboFault && !m_wboFaultSuppressed) {
        m_shown = PageId::Wbo;
    } else if (m_startActive) {
        m_shown = PageId::Start;
    } else if (m_wboInvalid && !m_wboInvalidSuppressed) {
        m_shown = PageId::Wbo;
    } else if (m_heatActive && !m_heatSuppressed) {
        m_shown        = PageId::Heat;
        m_heatUnlocked = true;  // 一度出たら電源を切るまで巡回に入る
    } else {
        m_shown = m_manual;
    }
}

void AutoPager::onDial(int clicks) {
    if (clicks == 0) {
        return;
    }
    // 回す起点: 表示中のページが巡回に入っていればそのページ、START などなら自動表示の前のページ
    const PageId base = (rotationIndex(m_shown) >= 0) ? m_shown : m_manual;

    // 成立している自動表示をすべて取り消す（SWR-110）
    if (m_startActive) {
        m_startCancelled = true;
        m_startActive    = false;
    }
    if (m_wboFault) {
        m_wboFaultSuppressed = true;
    }
    if (m_wboInvalid) {
        m_wboInvalidSuppressed = true;
    }
    if (m_heatActive) {
        m_heatSuppressed = true;
    }

    PageId list[kPageCount];
    const size_t n = rotation(list, kPageCount);
    int at         = rotationIndex(base);
    if (at < 0) {
        at = 0;
    }
    m_manual = list[wrapPage(at, clicks, static_cast<int>(n))];
    select();
}

size_t AutoPager::rotation(PageId* out, size_t cap) const {
    size_t n = 0;
    auto add = [&](PageId p) {
        if (n < cap) {
            out[n++] = p;
        }
    };
    for (PageId p : kRotationBase) {
        add(p);
    }
    if (m_heatUnlocked) {
        add(PageId::Heat);
    }
    add(PageId::Wbo);
    add(PageId::Lambda);
    return n;
}

int AutoPager::rotationIndex(PageId page) const {
    PageId list[kPageCount];
    const size_t n = rotation(list, kPageCount);
    for (size_t i = 0; i < n; ++i) {
        if (list[i] == page) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

}  // namespace cm
