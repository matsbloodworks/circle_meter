// SWE.4 ユニット検証: 信号モデル（鮮度・単位換算・設定）
// UT-05 〜 UT-09, UT-11 〜 UT-21, UT-23 〜 UT-25, UT-27, UT-28, UT-30  (docs/30_test_strategy.md §2)
#include <unity.h>

#include <atomic>
#include <cmath>
#include <cstring>
#include <initializer_list>
#include <new>
#include <string>
#include <thread>

#include "auto_pager.h"
#include "distance_meter.h"
#include "drive_sim.h"
#include "gauge_pages.h"
#include "button_fsm.h"
#include "config.h"
#include "display_filter.h"
#include "display_policy.h"
#include "display_text.h"
#include "lambda_sensor_state.h"
#include "ring_geometry.h"
#include "rusefi_decoder.h"
#include "signal_store.h"
#include "sweep_sim.h"
#include "units.h"
#include "user_config_apply.h"

using namespace cm;

namespace {
const LambdaZoneConfig kZones{0.75f, 0.85f, 1.03f, 1.10f};
const EgtConfig kEgt{850, 920};
}  // namespace

void setUp() {}
void tearDown() {}

// ---------------------------------------------------------------- UT-05
// SWR-27 / SYS-11: ゾーン境界は「下限 < λ <= 上限」
void test_UT05_zone_boundaries_exact() {
    TEST_ASSERT_EQUAL(static_cast<int>(LambdaZone::RichHeavy), static_cast<int>(zoneOf(0.60f, kZones)));
    TEST_ASSERT_EQUAL(static_cast<int>(LambdaZone::RichHeavy), static_cast<int>(zoneOf(0.75f, kZones)));
    TEST_ASSERT_EQUAL(static_cast<int>(LambdaZone::Rich), static_cast<int>(zoneOf(0.7501f, kZones)));
    TEST_ASSERT_EQUAL(static_cast<int>(LambdaZone::Rich), static_cast<int>(zoneOf(0.85f, kZones)));
    TEST_ASSERT_EQUAL(static_cast<int>(LambdaZone::Optimal), static_cast<int>(zoneOf(0.8501f, kZones)));
    TEST_ASSERT_EQUAL(static_cast<int>(LambdaZone::Optimal), static_cast<int>(zoneOf(1.00f, kZones)));
    TEST_ASSERT_EQUAL(static_cast<int>(LambdaZone::Optimal), static_cast<int>(zoneOf(1.03f, kZones)));
    TEST_ASSERT_EQUAL(static_cast<int>(LambdaZone::Lean), static_cast<int>(zoneOf(1.0301f, kZones)));
    TEST_ASSERT_EQUAL(static_cast<int>(LambdaZone::Lean), static_cast<int>(zoneOf(1.10f, kZones)));
    TEST_ASSERT_EQUAL(static_cast<int>(LambdaZone::LeanHeavy), static_cast<int>(zoneOf(1.1001f, kZones)));
    TEST_ASSERT_EQUAL(static_cast<int>(LambdaZone::LeanHeavy), static_cast<int>(zoneOf(1.50f, kZones)));
}

void test_UT05_float_and_fixed_point_agree() {
    // SWD-01 §1.3: raw(1e-4 固定小数点) 版と float 版が境界でも一致すること
    for (LambdaQ4 raw = 5000; raw <= 15000; ++raw) {
        const LambdaZone a = zoneOfQ4(raw, kZones);
        const LambdaZone b = zoneOf(fromQ4(raw), kZones);
        TEST_ASSERT_EQUAL(static_cast<int>(a), static_cast<int>(b));
    }
}

void test_UT05_custom_zones_applied() {
    const LambdaZoneConfig turbo{0.70f, 0.80f, 0.95f, 1.02f};
    TEST_ASSERT_EQUAL(static_cast<int>(LambdaZone::Lean), static_cast<int>(zoneOf(1.00f, turbo)));
    TEST_ASSERT_EQUAL(static_cast<int>(LambdaZone::Optimal), static_cast<int>(zoneOf(1.00f, kZones)));
}

void test_UT05_ring_ratio_clamped() {
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.0f, ringRatio(0.68f, 0.68f, 1.36f));
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 1.0f, ringRatio(1.36f, 0.68f, 1.36f));
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.5f, ringRatio(1.02f, 0.68f, 1.36f));
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.0f, ringRatio(0.10f, 0.68f, 1.36f));  // 下限未満
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 1.0f, ringRatio(9.00f, 0.68f, 1.36f));  // 上限超過
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.0f, ringRatio(1.00f, 1.36f, 0.68f));  // 不正レンジ
}

// ---------------------------------------------------------------- UT-06
// SWR-25 / SYS-14: λ <-> AFR
void test_UT06_lambda_to_afr() {
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 14.70f, lambdaToAfr(1.00f, kStoichGasoline));
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 12.495f, lambdaToAfr(0.85f, kStoichGasoline));
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 9.765f, lambdaToAfr(1.00f, 9.765f));  // E85
}

void test_UT06_round_trip() {
    for (float lam = 0.60f; lam <= 1.40f; lam += 0.01f) {
        const float afr  = lambdaToAfr(lam, kStoichGasoline);
        const float back = afrToLambda(afr, kStoichGasoline);
        TEST_ASSERT_FLOAT_WITHIN(1e-5f, lam, back);
    }
}

void test_UT06_zero_stoich_is_safe() {
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 0.0f, afrToLambda(14.7f, 0.0f));
}

// ---------------------------------------------------------------- UT-07
// SWR-28 / SYS-16: EGT 警告レベル
void test_UT07_egt_levels() {
    TEST_ASSERT_EQUAL(static_cast<int>(EgtLevel::Normal), static_cast<int>(levelOf(849.0f, kEgt)));
    TEST_ASSERT_EQUAL(static_cast<int>(EgtLevel::Warn), static_cast<int>(levelOf(850.0f, kEgt)));
    TEST_ASSERT_EQUAL(static_cast<int>(EgtLevel::Warn), static_cast<int>(levelOf(919.0f, kEgt)));
    TEST_ASSERT_EQUAL(static_cast<int>(EgtLevel::Danger), static_cast<int>(levelOf(920.0f, kEgt)));
    TEST_ASSERT_EQUAL(static_cast<int>(EgtLevel::Danger), static_cast<int>(levelOf(1200.0f, kEgt)));
}

void test_UT07_custom_thresholds() {
    const EgtConfig turbo{780, 860};
    TEST_ASSERT_EQUAL(static_cast<int>(EgtLevel::Warn), static_cast<int>(levelOf(800.0f, turbo)));
    TEST_ASSERT_EQUAL(static_cast<int>(EgtLevel::Normal), static_cast<int>(levelOf(800.0f, kEgt)));
}

// ---------------------------------------------------------------- UT-08
// SWR-20/21/22 / SYS-40/41 / RSK-01: 鮮度管理
void test_UT08_freshness_thresholds() {
    SignalStore st;
    st.update(SignalId::Lambda1, 0.95f, 1000);

    TEST_ASSERT_EQUAL(static_cast<int>(Freshness::Fresh),
                      static_cast<int>(st.snapshot(1000).freshnessOf(SignalId::Lambda1)));
    TEST_ASSERT_EQUAL(static_cast<int>(Freshness::Fresh),
                      static_cast<int>(st.snapshot(1499).freshnessOf(SignalId::Lambda1)));
    TEST_ASSERT_EQUAL(static_cast<int>(Freshness::Stale),
                      static_cast<int>(st.snapshot(1500).freshnessOf(SignalId::Lambda1)));
    TEST_ASSERT_EQUAL(static_cast<int>(Freshness::Stale),
                      static_cast<int>(st.snapshot(2999).freshnessOf(SignalId::Lambda1)));
    TEST_ASSERT_EQUAL(static_cast<int>(Freshness::Lost),
                      static_cast<int>(st.snapshot(3000).freshnessOf(SignalId::Lambda1)));
}

void test_UT08_never_received_is_lost() {
    SignalStore st;
    TEST_ASSERT_EQUAL(static_cast<int>(Freshness::Lost),
                      static_cast<int>(st.snapshot(0).freshnessOf(SignalId::Egt1)));
}

void test_UT08_lost_signal_must_not_leak_stale_value() {
    // RSK-01（最上位ハザード）: 途絶後に古い値を返してはならない
    SignalStore st;
    st.update(SignalId::Lambda1, 0.95f, 1000);

    float out = -1.0f;
    TEST_ASSERT_TRUE(st.snapshot(1400).get(SignalId::Lambda1, out));
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.95f, out);

    // Stale では表示を続けてよい（グレー化は UI 側の責務）
    out = -1.0f;
    TEST_ASSERT_TRUE(st.snapshot(1600).get(SignalId::Lambda1, out));

    // Lost では false を返し、out を書き換えない
    out = -1.0f;
    TEST_ASSERT_FALSE(st.snapshot(3500).get(SignalId::Lambda1, out));
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, -1.0f, out);
}

void test_UT08_snapshot_is_per_signal() {
    SignalStore st;
    st.update(SignalId::Lambda1, 0.95f, 1000);
    st.update(SignalId::Egt1, 800.0f, 2900);

    const Snapshot s = st.snapshot(3000);
    float v          = 0.0f;
    TEST_ASSERT_FALSE(s.get(SignalId::Lambda1, v));  // 2000ms 経過 -> Lost
    TEST_ASSERT_TRUE(s.get(SignalId::Egt1, v));      // 100ms -> Fresh
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 800.0f, v);
}

void test_UT08_status_bit_helper() {
    SignalStore st;
    st.update(SignalId::StatusFlags, static_cast<float>(status_bit::kCheckEngine | status_bit::kFuelPump),
              1000);

    const Snapshot s = st.snapshot(1100);
    bool bit         = false;
    TEST_ASSERT_TRUE(s.statusBit(status_bit::kCheckEngine, bit));
    TEST_ASSERT_TRUE(bit);
    TEST_ASSERT_TRUE(s.statusBit(status_bit::kLambdaProtect, bit));
    TEST_ASSERT_FALSE(bit);

    // Lost のときはフラグも取得できない
    TEST_ASSERT_FALSE(st.snapshot(5000).statusBit(status_bit::kCheckEngine, bit));
}

// ---------------------------------------------------------------- UT-09
// SWR-23 / SYS-42 / RSK-09: 無効値
void test_UT09_invalid_values_rejected_before_store() {
    // デコーダの妥当性判定を通った値だけをストアに入れる、という運用を模擬する
    SignalStore st;

    const float lambdaFromEcu = 0.0f;  // センサ未ウォームアップ
    if (rusefi::isLambdaValid(lambdaFromEcu)) {
        st.update(SignalId::Lambda1, lambdaFromEcu, 1000);
    }
    const float egtFromEcu = 0.0f;  // EGT1 未構成
    if (rusefi::isEgtValid(egtFromEcu)) {
        st.update(SignalId::Egt1, egtFromEcu, 1000);
    }

    float v = -1.0f;
    TEST_ASSERT_FALSE(st.snapshot(1000).get(SignalId::Lambda1, v));
    TEST_ASSERT_FALSE(st.snapshot(1000).get(SignalId::Egt1, v));
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, -1.0f, v);
}

// ---------------------------------------------------------------- UT-11
// SWR-24: 1 次ローパス
void test_UT11_lpf_step_response() {
    Lpf1 f;
    f.configure(80.0f);
    f.reset(0.0f);

    // dt=33ms, tau=80ms -> alpha = 33/113 = 0.29204
    const float y1 = f.update(1.0f, 33);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.292035f, y1);

    const float y2 = f.update(1.0f, 33);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, y1 + 0.292035f * (1.0f - y1), y2);
}

void test_UT11_lpf_zero_dt_holds_value() {
    Lpf1 f;
    f.configure(80.0f);
    f.reset(0.5f);
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 0.5f, f.update(1.0f, 0));
}

void test_UT11_lpf_reset_jumps_immediately() {
    Lpf1 f;
    f.configure(200.0f);
    f.reset(0.0f);
    f.update(1000.0f, 33);
    f.reset(845.0f);
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 845.0f, f.value());
}

void test_UT11_lpf_first_update_seeds_value() {
    // 未初期化のまま update すると初回入力で seed される（起動直後の緩慢な立ち上がりを防ぐ）
    Lpf1 f;
    f.configure(80.0f);
    TEST_ASSERT_FALSE(f.initialized());
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 0.93f, f.update(0.93f, 33));
    TEST_ASSERT_TRUE(f.initialized());
}

// ---------------------------------------------------------------- UT-12
// SWR-64: ボタンの短押し / 長押し / チャタリング除去
namespace {
/// ボタンを押し、hold ms 保持してから離す。その間 1ms 刻みで FSM を回し、
/// 発生したイベントを返す（複数発生した場合は最初の 1 件）。
ButtonEvent pressFor(ButtonFsm& b, uint32_t startMs, uint32_t holdMs, uint32_t tailMs = 200) {
    ButtonEvent first  = ButtonEvent::None;
    const uint32_t end = startMs + holdMs + tailMs;
    for (uint32_t t = startMs; t <= end; ++t) {
        const bool pressed  = (t >= startMs) && (t < startMs + holdMs);
        const ButtonEvent e = b.update(pressed, t);
        if (e != ButtonEvent::None && first == ButtonEvent::None)
            first = e;
    }
    return first;
}
}  // namespace

void test_UT12_chatter_is_ignored() {
    ButtonFsm b;
    TEST_ASSERT_EQUAL(static_cast<int>(ButtonEvent::None), static_cast<int>(pressFor(b, 100, 10)));
    TEST_ASSERT_EQUAL(static_cast<int>(ButtonEvent::None), static_cast<int>(pressFor(b, 1000, 19)));
}

void test_UT12_short_press() {
    ButtonFsm b;
    TEST_ASSERT_EQUAL(static_cast<int>(ButtonEvent::Short), static_cast<int>(pressFor(b, 100, 100)));
    b.reset();
    TEST_ASSERT_EQUAL(static_cast<int>(ButtonEvent::Short), static_cast<int>(pressFor(b, 100, 599)));
}

void test_UT12_between_short_and_long_yields_nothing() {
    // 600ms 以上 1500ms 未満で離した場合は短押しにも長押しにもしない
    ButtonFsm b;
    TEST_ASSERT_EQUAL(static_cast<int>(ButtonEvent::None), static_cast<int>(pressFor(b, 100, 900)));
}

void test_UT12_long_press_fires_once_before_release() {
    ButtonFsm b;
    ButtonEvent first = ButtonEvent::None;
    int longCount     = 0;
    int shortCount    = 0;
    // 3 秒押しっぱなしにしてから離す
    for (uint32_t t = 0; t <= 3500; ++t) {
        const bool pressed  = (t >= 100) && (t < 3100);
        const ButtonEvent e = b.update(pressed, t);
        if (e == ButtonEvent::Long) {
            ++longCount;
            if (first == ButtonEvent::None)
                first = e;
        }
        if (e == ButtonEvent::Short)
            ++shortCount;
    }
    TEST_ASSERT_EQUAL(static_cast<int>(ButtonEvent::Long), static_cast<int>(first));
    TEST_ASSERT_EQUAL_INT(1, longCount);   // 1 回だけ
    TEST_ASSERT_EQUAL_INT(0, shortCount);  // 離しても短押しにならない
}

// ---------------------------------------------------------------- UT-13
// SWR-80/81 / SWD-04: 設定の検証
void test_UT13_default_config_is_valid() {
    const Config c = defaultConfig();
    TEST_ASSERT_TRUE(validate(c));
}

void test_UT13_crc_is_independent_of_padding() {
    // 構造体のメモリ像をそのまま CRC にかけるとパディングの不定値が混ざり、
    // 同じ設定値でも CRC が変わりうる（SWD-04）。フィールド単位で積んでいることを確認する。
    alignas(Config) unsigned char rawA[sizeof(Config)];
    alignas(Config) unsigned char rawB[sizeof(Config)];
    memset(rawA, 0x00, sizeof(rawA));
    memset(rawB, 0xFF, sizeof(rawB));

    Config* a = new (rawA) Config();
    Config* b = new (rawB) Config();
    *a        = defaultConfig();
    *b        = defaultConfig();

    TEST_ASSERT_EQUAL_UINT32(computeCrc(*a), computeCrc(*b));
    TEST_ASSERT_TRUE(validate(*a));
    TEST_ASSERT_TRUE(validate(*b));
}

void test_UT13_every_field_affects_crc() {
    // computeCrc へのフィールド追加漏れを検出する
    const Config base = defaultConfig();

    Config c   = base;
    c.lastPage = 3;
    TEST_ASSERT_NOT_EQUAL(computeCrc(base), computeCrc(c));

    c               = base;
    c.canExtendedId = true;
    TEST_ASSERT_NOT_EQUAL(computeCrc(base), computeCrc(c));

    c             = base;
    c.egt.dangerC = 950;
    TEST_ASSERT_NOT_EQUAL(computeCrc(base), computeCrc(c));

    c                  = base;
    c.zones.optimalMax = 1.05f;
    TEST_ASSERT_NOT_EQUAL(computeCrc(base), computeCrc(c));

    c               = base;
    c.buzzerEnabled = false;
    TEST_ASSERT_NOT_EQUAL(computeCrc(base), computeCrc(c));

    c           = base;
    c.dialStyle = static_cast<uint8_t>(DialStyle::Ring);
    TEST_ASSERT_NOT_EQUAL(computeCrc(base), computeCrc(c));
}

void test_UT13_crc_mismatch_detected() {
    Config c     = defaultConfig();
    c.brightness = 2;  // CRC を更新せずに値だけ変える
    TEST_ASSERT_FALSE(validate(c));
    c.crc32 = computeCrc(c);
    TEST_ASSERT_TRUE(validate(c));
}

void test_UT13_version_mismatch_detected() {
    Config c  = defaultConfig();
    c.version = kConfigVersion + 1;
    c.crc32   = computeCrc(c);
    TEST_ASSERT_FALSE(validate(c));
}

void test_UT13_monotonic_violation_rejected() {
    Config c = defaultConfig();

    c.zones.richMax = 0.70f;  // richHeavyMax(0.75) より小さい
    TEST_ASSERT_FALSE(validateMonotonic(c));
    c.crc32 = computeCrc(c);
    TEST_ASSERT_FALSE(validate(c));

    c        = defaultConfig();
    c.ringHi = 1.05f;  // leanMax(1.10) より小さい
    c.crc32  = computeCrc(c);
    TEST_ASSERT_FALSE(validate(c));

    c        = defaultConfig();
    c.ringLo = 0.80f;  // richHeavyMax(0.75) より大きい
    c.crc32  = computeCrc(c);
    TEST_ASSERT_FALSE(validate(c));
}

void test_UT13_range_violations_rejected() {
    Config c = defaultConfig();

    c.stoich = 0.0f;
    c.crc32  = computeCrc(c);
    TEST_ASSERT_FALSE(validate(c));

    c            = defaultConfig();
    c.brightness = 0;
    c.crc32      = computeCrc(c);
    TEST_ASSERT_FALSE(validate(c));

    c            = defaultConfig();
    c.brightness = 6;
    c.crc32      = computeCrc(c);
    TEST_ASSERT_FALSE(validate(c));

    c           = defaultConfig();
    c.egt.warnC = 950;  // dangerC(920) 以上は不正
    c.crc32     = computeCrc(c);
    TEST_ASSERT_FALSE(validate(c));

    c                = defaultConfig();
    c.canBitrateKbps = 125;
    c.crc32          = computeCrc(c);
    TEST_ASSERT_FALSE(validate(c));

    c           = defaultConfig();
    c.dialStyle = static_cast<uint8_t>(DialStyle::Count);  // SYS-21: 範囲外のデザイン
    c.crc32     = computeCrc(c);
    TEST_ASSERT_FALSE(validate(c));
}

// ---------------------------------------------------------------- UT-14
// SWD-02 §2.3: 32bit ミリ秒カウンタのラップアラウンド
void test_UT14_millis_wraparound() {
    SignalStore st;
    st.update(SignalId::Lambda1, 0.95f, 0xFFFFFF00u);

    // 0xFFFFFF00 -> 0x00000050 は 336ms 経過 -> Fresh（ラップをまたいでも正しく減算できる）
    const Snapshot s = st.snapshot(0x00000050u);
    TEST_ASSERT_EQUAL(static_cast<int>(Freshness::Fresh), static_cast<int>(s.freshnessOf(SignalId::Lambda1)));

    // 0xFFFFFF00 -> 0x00000100 は 512ms 経過 -> Stale
    TEST_ASSERT_EQUAL(static_cast<int>(Freshness::Stale),
                      static_cast<int>(st.snapshot(0x00000100u).freshnessOf(SignalId::Lambda1)));

    // 0xFFFFFF00 -> 0x00000500 は 1536ms 経過 -> Stale
    TEST_ASSERT_EQUAL(static_cast<int>(Freshness::Stale),
                      static_cast<int>(st.snapshot(0x00000500u).freshnessOf(SignalId::Lambda1)));

    // 0xFFFFFF00 -> 0x00000900 は 2560ms 経過 -> Lost
    TEST_ASSERT_EQUAL(static_cast<int>(Freshness::Lost),
                      static_cast<int>(st.snapshot(0x00000900u).freshnessOf(SignalId::Lambda1)));
}

// ---------------------------------------------------------------- UT-15
// SWD-02 / DOC-21 §5.1: seqlock の読み出しが書き込みと競合しても、
// 受信中の信号を Lost と報告してはならない。
// 実機で「受信は 120 f/s で継続しているのに一瞬だけ NO SIGNAL が出る」という形で
// 踏んだ不具合の回帰テスト。
//
// 論理時刻を固定して呼ぶため鮮度は常に Fresh のはず。ここで Lost が観測されたら、
// スナップショットが一度も埋められずに返ったことを意味する。

/// 書き込みを止めずに回し続けるスレッド。
/// busyGap を 0 にすると seqlock のデューティが 100 % に近くなり、
/// 読み出しが構造的に成立しなくなる（seqlock の既知の性質。飢餓）。
struct Writer {
    SignalStore& st;
    uint32_t t;
    int busyGap;
    std::atomic<bool> stop{false};
    std::thread th;

    Writer(SignalStore& s, uint32_t time, int gap) : st(s), t(time), busyGap(gap) {
        th = std::thread([this] {
            float v = 0.70f;
            while (!stop.load(std::memory_order_relaxed)) {
                v = (v > 1.29f) ? 0.70f : v + 0.01f;
                // 2 つの λ は常に同じ値に保つ。読み側で食い違ったら世代が混ざっている。
                st.update(SignalId::Lambda1, v, t);
                st.update(SignalId::Lambda2, v, t);
                st.update(SignalId::Egt1, 500.0f, t);
                for (volatile int k = 0; k < busyGap; ++k) {
                }
            }
        });
    }
    ~Writer() {
        stop.store(true, std::memory_order_relaxed);
        th.join();
    }
};

/// 書き込みが飢餓を起こすほど高頻度でも、受信済みの信号を Lost と報告しないこと。
/// 旧実装は空のスナップショットを返すため必ず失敗する。
void test_UT15_no_false_lost_even_when_reader_starves() {
    SignalStore st;
    constexpr uint32_t kT = 1000;

    st.update(SignalId::Lambda1, 0.95f, kT);
    st.update(SignalId::Lambda2, 0.95f, kT);
    st.update(SignalId::Egt1, 500.0f, kT);
    (void)st.snapshot(kT);  // 競合の無い状態で 1 回確定させる（起動直後に相当）

    Writer w(st, kT, 0);  // 隙間なしで書き込み続ける = 読み出しは飢餓になりうる

    int lostSeen = 0;
    for (int i = 0; i < 100000; ++i) {
        const Snapshot s = st.snapshot(kT);
        float v          = 0.0f;
        if (!s.get(SignalId::Lambda1, v)) {
            ++lostSeen;
        }
        if (!s.get(SignalId::Egt1, v)) {
            ++lostSeen;
        }
    }
    TEST_ASSERT_EQUAL_INT(0, lostSeen);
}

/// 実機相当の書き込み頻度（隙間あり）なら、スナップショットは毎回成立すること。
/// 書き込み中に待たずリトライする旧実装ではここが 0 にならない。
void test_UT15_snapshot_succeeds_under_realistic_load() {
    SignalStore st;
    constexpr uint32_t kT = 1000;

    st.update(SignalId::Lambda1, 0.95f, kT);
    (void)st.snapshot(kT);

    Writer w(st, kT, 2000);  // 書き込みのあいだに十分な隙間を空ける

    for (int i = 0; i < 20000; ++i) {
        (void)st.snapshot(kT);
    }
    TEST_ASSERT_EQUAL_UINT32(0, st.snapshotFailures());
}

/// 世代が混ざらない（ティアリングしない）こと。
void test_UT15_snapshot_is_not_torn() {
    SignalStore st;
    constexpr uint32_t kT = 1000;
    st.update(SignalId::Lambda1, 1.0f, kT);
    st.update(SignalId::Lambda2, 1.0f, kT);
    (void)st.snapshot(kT);

    Writer w(st, kT, 200);

    int mismatched = 0;
    for (int i = 0; i < 50000; ++i) {
        const Snapshot s = st.snapshot(kT);
        float a = 0.0f, b = 0.0f;
        if (s.get(SignalId::Lambda1, a) && s.get(SignalId::Lambda2, b)) {
            // Lambda1 を書いた直後・Lambda2 を書く前の世代を読むのは正当なので、
            // 差は 1 ステップ (0.01) 以内に収まるはず。それ以上は破損を意味する。
            const float diff = (a > b) ? (a - b) : (b - a);
            if (diff > 0.011f && diff < 0.58f) {
                ++mismatched;
            }
        }
    }
    TEST_ASSERT_EQUAL_INT(0, mismatched);
}

// ---------------------------------------------------------------- UT-16
// SWD-02: 更新時刻が読み出し時刻より「未来」でも Lost にしてはならない。
//
// UI タスクは loop() の先頭で millis() を取り、描画に十数ミリ秒かけてから
// スナップショットを取る。その間に CAN タスク（別コア）がより新しい時刻で更新するため、
// lastUpdateMs > takenAtMs になりうる。単純な符号なし減算ではアンダーフローして
// 巨大な値になり「2000ms 以上更新なし」と誤判定され、受信中なのに NO SIGNAL が出る。
// 実機の走行模擬で ageL=4294967287 (= -9) として観測した不具合の回帰テスト。
void test_UT16_future_timestamp_is_not_lost() {
    SignalStore st;

    // 読み出し時刻より 9ms 未来に更新された状態を作る
    st.update(SignalId::Lambda1, 0.95f, 1009);

    const Snapshot s = st.snapshot(1000);
    TEST_ASSERT_EQUAL(static_cast<int>(Freshness::Fresh), static_cast<int>(s.freshnessOf(SignalId::Lambda1)));
    TEST_ASSERT_EQUAL_UINT32(0, s.ageMs(SignalId::Lambda1));

    float v = 0.0f;
    TEST_ASSERT_TRUE(s.get(SignalId::Lambda1, v));
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.95f, v);
}

void test_UT16_future_timestamp_across_wraparound() {
    // ラップアラウンドをまたいで「未来」に更新された場合も Fresh として扱うこと。
    // 読み出しが 0xFFFFFFF0、更新が 0x00000005（ラップ後）= 21ms 未来。
    SignalStore st;
    st.update(SignalId::Egt1, 500.0f, 0x00000005u);
    const Snapshot s = st.snapshot(0xFFFFFFF0u);
    TEST_ASSERT_EQUAL(static_cast<int>(Freshness::Fresh), static_cast<int>(s.freshnessOf(SignalId::Egt1)));
    TEST_ASSERT_EQUAL_UINT32(0, s.ageMs(SignalId::Egt1));

    // 「未来」を 0 に丸めても、本当に古い信号まで Fresh にしてはならない。
    SignalStore st2;
    st2.update(SignalId::Egt1, 500.0f, 0xFFFFFF00u);
    const Snapshot s2 = st2.snapshot(0x00000900u);  // 2560ms 経過
    TEST_ASSERT_EQUAL(static_cast<int>(Freshness::Lost), static_cast<int>(s2.freshnessOf(SignalId::Egt1)));
    TEST_ASSERT_EQUAL_UINT32(2560, s2.ageMs(SignalId::Egt1));
}

// ---------------------------------------------------------------- UT-17
// SWD-08 / DEC-05: リングの無効領域を差分に絞るための外接矩形
void test_UT17_ratio_to_angle_clamps() {
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 135.0f, ring_geometry::angleOfRatio(0.0f, 135.0f, 270.0f));
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 270.0f, ring_geometry::angleOfRatio(0.5f, 135.0f, 270.0f));
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 405.0f, ring_geometry::angleOfRatio(1.0f, 135.0f, 270.0f));
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 135.0f, ring_geometry::angleOfRatio(-3.0f, 135.0f, 270.0f));
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 405.0f, ring_geometry::angleOfRatio(9.0f, 135.0f, 270.0f));
}

void test_UT17_sector_bounds_contain_every_arc_point() {
    // 開始角と掃引角を振り、扇形上のどの点（内周・中間・外周）も矩形に入ること
    constexpr int kCx = 240, kCy = 240, kRi = 192, kRo = 236;
    for (int start = 0; start < 360; start += 15) {
        for (int sweep = 5; sweep <= 355; sweep += 50) {
            const IntRect b = ring_geometry::annularSectorBounds(
                kCx, kCy, kRi, kRo, static_cast<float>(start), static_cast<float>(sweep), 0);
            for (int a = 0; a <= sweep; a += 1) {
                const float rad = (static_cast<float>(start + a)) * ring_geometry::kPi / 180.0f;
                for (int r : {kRi, (kRi + kRo) / 2, kRo}) {
                    const float x = kCx + r * std::cos(rad);
                    const float y = kCy + r * std::sin(rad);
                    TEST_ASSERT_TRUE_MESSAGE(x >= b.x1 - 1 && x <= b.x2 + 1 && y >= b.y1 - 1 && y <= b.y2 + 1,
                                             "arc point outside bounds");
                }
            }
        }
    }
}

void test_UT17_small_change_is_a_small_area() {
    // 1 フレーム分の変化（約 2°）は、全画面（230,400 px）の 2% 未満に収まること。
    // これが SYS-12 を満たす前提（全面再描画は 16 fps）
    const IntRect b = ring_geometry::annularSectorBounds(240, 240, 192, 236, 270.0f, 2.0f, 2);
    TEST_ASSERT_TRUE(b.pixels() < 230400 / 50);
    // 逆に、全周なら円全体の外接矩形になる
    const IntRect full = ring_geometry::annularSectorBounds(240, 240, 192, 236, 0.0f, 360.0f, 0);
    TEST_ASSERT_EQUAL_INT(4, full.x1);
    TEST_ASSERT_EQUAL_INT(476, full.x2);
    TEST_ASSERT_EQUAL_INT(4, full.y1);
    TEST_ASSERT_EQUAL_INT(476, full.y2);
}

void test_UT17_negative_sweep_is_normalised() {
    const IntRect a = ring_geometry::annularSectorBounds(240, 240, 192, 236, 200.0f, 30.0f, 0);
    const IntRect b = ring_geometry::annularSectorBounds(240, 240, 192, 236, 230.0f, -30.0f, 0);
    TEST_ASSERT_EQUAL_INT(a.x1, b.x1);
    TEST_ASSERT_EQUAL_INT(a.y1, b.y1);
    TEST_ASSERT_EQUAL_INT(a.x2, b.x2);
    TEST_ASSERT_EQUAL_INT(a.y2, b.y2);
}

// ---------------------------------------------------------------- UT-18
// SWR-100: スイープ生成
void test_UT18_sweep_stays_in_range_and_reaches_both_ends() {
    SweepSim sim;
    float minL = 9.0f, maxL = 0.0f, maxEgt = 0.0f;
    for (int i = 0; i < 20000; ++i) {  // 33 ms * 20000 = 660 s
        const SweepOutput o = sim.step(33);
        TEST_ASSERT_TRUE(o.lambda >= SweepSim::kLambdaLo - 1e-4f && o.lambda <= SweepSim::kLambdaHi + 1e-4f);
        minL   = (o.lambda < minL) ? o.lambda : minL;
        maxL   = (o.lambda > maxL) ? o.lambda : maxL;
        maxEgt = (o.egtC > maxEgt) ? o.egtC : maxEgt;
    }
    TEST_ASSERT_FLOAT_WITHIN(0.01f, SweepSim::kLambdaLo, minL);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, SweepSim::kLambdaHi, maxL);
    // 上端で EGT DANGER（既定 920 °C）まで届く = 警告表示も目視できる
    TEST_ASSERT_TRUE(maxEgt >= 920.0f);
}

void test_UT18_sweep_visits_every_zone() {
    SweepSim sim;
    bool seen[5] = {false, false, false, false, false};
    for (int i = 0; i < 1000; ++i) {
        seen[static_cast<int>(zoneOf(sim.step(33).lambda, kZones))] = true;
    }
    for (bool s : seen) {
        TEST_ASSERT_TRUE(s);
    }
}

void test_UT18_egt_is_quantised_like_rusefi() {
    // 実機の EGT は 5 °C 刻み（DOC-13）。1 °C 刻みだと実機より重い描画負荷を測ってしまう
    SweepSim sim;
    for (int i = 0; i < 1000; ++i) {
        const float egt = sim.step(33).egtC;
        TEST_ASSERT_FLOAT_WITHIN(1e-3f, 0.0f, std::fmod(egt, 5.0f));
    }
}

void test_UT18_seek_and_hold() {
    SweepSim sim;
    sim.seek(0.5f);
    const SweepOutput a = sim.step(0);  // dt = 0 は進めない
    const SweepOutput b = sim.step(0);
    TEST_ASSERT_EQUAL_FLOAT(a.lambda, b.lambda);
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 1.02f, a.lambda);  // 0.68 と 1.36 の中点
    sim.seek(7.0f);                                    // 範囲外はクランプ
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, SweepSim::kLambdaHi, sim.step(0).lambda);
}

void test_UT18_sweep_survives_huge_dt() {
    SweepSim sim;
    const SweepOutput o = sim.step(100000);  // 1 往復以上
    TEST_ASSERT_TRUE(o.lambda >= SweepSim::kLambdaLo - 1e-4f && o.lambda <= SweepSim::kLambdaHi + 1e-4f);
}

// ---------------------------------------------------------------- UT-19
// SYS-20 / SWR-46: 輝度テーブルと EGT 点滅
void test_UT19_brightness_table() {
    TEST_ASSERT_EQUAL_UINT8(10, brightnessPercent(1));
    TEST_ASSERT_EQUAL_UINT8(25, brightnessPercent(2));
    TEST_ASSERT_EQUAL_UINT8(50, brightnessPercent(3));
    TEST_ASSERT_EQUAL_UINT8(75, brightnessPercent(4));
    TEST_ASSERT_EQUAL_UINT8(100, brightnessPercent(5));
    TEST_ASSERT_EQUAL_UINT8(10, brightnessPercent(0));  // 範囲外はクランプ
    TEST_ASSERT_EQUAL_UINT8(100, brightnessPercent(200));
}

void test_UT19_egt_blink_is_2hz() {
    TEST_ASSERT_TRUE(egtBlinkOn(0));
    TEST_ASSERT_TRUE(egtBlinkOn(249));
    TEST_ASSERT_FALSE(egtBlinkOn(250));
    TEST_ASSERT_FALSE(egtBlinkOn(499));
    TEST_ASSERT_TRUE(egtBlinkOn(500));
    // 1 秒の間に消灯 -> 点灯の立ち上がりが 500 ms と 1000 ms の 2 回ある（2 Hz）
    int rising = 0;
    bool prev  = egtBlinkOn(0);
    for (uint32_t t = 1; t <= 1000; ++t) {
        const bool cur = egtBlinkOn(t);
        rising += (!prev && cur) ? 1 : 0;
        prev = cur;
    }
    TEST_ASSERT_EQUAL_INT(2, rising);
}

// ---------------------------------------------------------------- UT-20
// DEC-10: 浮かせた針を長さ方向に分割した外接矩形
void test_UT20_needle_segments_contain_the_needle() {
    constexpr float kBase = 110.0f, kTip = 224.0f, kW = 9.0f;
    constexpr int kSeg = 6;
    for (int a = 0; a < 360; a += 7) {
        const float deg = static_cast<float>(a);
        const float rad = deg * ring_geometry::kPi / 180.0f;
        const float dx = std::cos(rad), dy = std::sin(rad), nx = -dy, ny = dx;
        // 針の上の点を細かく取り、どれかの区間の矩形に入ること
        for (int i = 0; i <= 100; ++i) {
            const float t  = static_cast<float>(i) / 100.0f;
            const float r  = kBase + (kTip - kBase) * t;
            const float hw = 0.5f * kW * (1.0f - t);
            for (float s : {-1.0f, 0.0f, 1.0f}) {
                const float x = 240.0f + r * dx + s * hw * nx;
                const float y = 240.0f + r * dy + s * hw * ny;
                bool inside   = false;
                for (int k = 0; k < kSeg && !inside; ++k) {
                    const IntRect b =
                        ring_geometry::needleSegmentBounds(240, 240, deg, kBase, kTip, kW, k, kSeg, 0);
                    inside = x >= b.x1 - 1 && x <= b.x2 + 1 && y >= b.y1 - 1 && y <= b.y2 + 1;
                }
                TEST_ASSERT_TRUE_MESSAGE(inside, "needle point outside all segments");
            }
        }
    }
}

void test_UT20_segments_are_smaller_than_whole_bounds() {
    // 45° の針は外接矩形が最も無駄になる。6 分割の合計はその半分未満（実測 約 0.4 倍）
    int32_t sum = 0;
    for (int k = 0; k < 6; ++k) {
        sum += ring_geometry::needleSegmentBounds(240, 240, 45.0f, 110.0f, 224.0f, 9.0f, k, 6, 2).pixels();
    }
    const IntRect whole = ring_geometry::needleSegmentBounds(240, 240, 45.0f, 110.0f, 224.0f, 9.0f, 0, 1, 2);
    TEST_ASSERT_TRUE(sum * 2 < whole.pixels());
}

// ---------------------------------------------------------------- UT-21
// RSK-01 / SWR-24 / SWR-49: 表示値の判定（λ は WBO から: SYS-03）
namespace {
void updWbo(SignalStore& st, float lambda, uint32_t t) {
    st.update(SignalId::WboLambda, lambda, t);
    st.update(SignalId::WboValid, 1.0f, t);
}
}  // namespace

void test_UT21_lost_gives_no_value() {
    SignalStore store;
    DisplayFilter f;
    const Config cfg = defaultConfig();
    updWbo(store, 1.00f, 1000);
    DisplayValues v = f.update(store.snapshot(1000), cfg);
    TEST_ASSERT_TRUE(v.hasLambda);
    v = f.update(store.snapshot(1000 + kLostAfterMs + 10), cfg);  // 途絶
    TEST_ASSERT_FALSE(v.hasLambda);
    TEST_ASSERT_EQUAL(static_cast<int>(Freshness::Lost), static_cast<int>(v.lambdaFr));
}

void test_UT21_recovery_does_not_glide_from_old_value() {
    SignalStore store;
    DisplayFilter f;
    const Config cfg = defaultConfig();
    updWbo(store, 0.80f, 1000);
    f.update(store.snapshot(1000), cfg);
    f.update(store.snapshot(1033), cfg);
    f.update(store.snapshot(1000 + kLostAfterMs + 10), cfg);  // Lost
    // 復帰した最初の値がそのまま出る（0.80 から 1.20 へ LPF で泳がない）
    updWbo(store, 1.20f, 4000);
    const DisplayValues v = f.update(store.snapshot(4000), cfg);
    TEST_ASSERT_TRUE(v.hasLambda);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 1.20f, v.lambda);
}

void test_UT21_lpf_and_stale_and_levels() {
    SignalStore store;
    DisplayFilter f;
    const Config cfg = defaultConfig();
    updWbo(store, 1.00f, 1000);
    store.update(SignalId::Egt1, 900.0f, 1000);
    f.update(store.snapshot(1000), cfg);
    updWbo(store, 0.80f, 1033);
    const DisplayValues v1 = f.update(store.snapshot(1033), cfg);
    TEST_ASSERT_TRUE(v1.lambda < 1.00f && v1.lambda > 0.80f);  // 時定数 80 ms で途中まで
    TEST_ASSERT_EQUAL(static_cast<int>(EgtLevel::Warn), static_cast<int>(v1.egtLevel));
    const DisplayValues v2 = f.update(store.snapshot(1033 + kStaleAfterMs + 10), cfg);
    TEST_ASSERT_TRUE(v2.hasLambda);
    TEST_ASSERT_TRUE(v2.lambdaStale);
}

// SYS-41 / RSK-01: 届いていない値は has = false（M面は "--" を出す）。油圧は kPa -> kgf/cm2
void test_UT21_missing_values_and_oil_pressure_unit() {
    SignalStore store;
    DisplayFilter f;
    const Config cfg = defaultConfig();
    DisplayValues v = f.update(store.snapshot(1000), cfg);
    TEST_ASSERT_FALSE(v.hasClt);
    TEST_ASSERT_FALSE(v.hasBatt);
    TEST_ASSERT_FALSE(v.hasTps);
    TEST_ASSERT_FALSE(v.hasBaro);
    TEST_ASSERT_FALSE(v.hasIscv);
    TEST_ASSERT_FALSE(v.hasEgt);

    store.update(SignalId::OilPressure, 392.266f, 1000);  // 4.0 kgf/cm2
    store.update(SignalId::Tps, 55.0f, 1000);
    store.update(SignalId::Baro, 100.5f, 1000);
    v = f.update(store.snapshot(1000), cfg);
    TEST_ASSERT_TRUE(v.hasOilP);
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 4.0f, v.oilPressKgfCm2);
    TEST_ASSERT_TRUE(v.hasTps);
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 55.0f, v.tpsPercent);
    TEST_ASSERT_TRUE(v.hasBaro);
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 100.5f, v.baroKpa);

    v = f.update(store.snapshot(1000 + kLostAfterMs + 10), cfg);  // 途絶したら無し
    TEST_ASSERT_FALSE(v.hasOilP);
    TEST_ASSERT_FALSE(v.hasTps);
}

// ---------------------------------------------------------------- UT-23
// SWR-29: λ センサの状態判定の優先順位（λ・状態・温度は WBO。SYS-03 / DEC-11）
void test_UT23_no_wbo_frames() {
    SignalStore store;
    // 何も届いていない -> 通信なし
    TEST_ASSERT_EQUAL(static_cast<int>(LambdaSensorState::NoSignal),
                      static_cast<int>(classifyLambdaSensor(store.snapshot(1000)).state));
    // ECU だけ届く -> WBO だけの問題
    store.update(SignalId::StatusFlags, 0.0f, 1000);
    TEST_ASSERT_EQUAL(static_cast<int>(LambdaSensorState::NoWbo),
                      static_cast<int>(classifyLambdaSensor(store.snapshot(1000)).state));
}

void test_UT23_valid_lambda_is_ok() {
    SignalStore store;
    store.update(SignalId::WboLambda, 1.0f, 1000);
    store.update(SignalId::WboValid, 1.0f, 1000);
    store.update(SignalId::WboStatus, 2.0f, 1000);
    TEST_ASSERT_EQUAL(static_cast<int>(LambdaSensorState::Ok),
                      static_cast<int>(classifyLambdaSensor(store.snapshot(1000)).state));
}

void test_UT23_wbo_states_with_temperature() {
    const struct {
        float status;
        LambdaSensorState expect;
    } cases[] = {{0.0f, LambdaSensorState::SensorOff},     {1.0f, LambdaSensorState::WarmingUp},
                 {2.0f, LambdaSensorState::Check},         {3.0f, LambdaSensorState::FaultNoHeat},
                 {4.0f, LambdaSensorState::FaultOverheat}, {5.0f, LambdaSensorState::FaultUnderheat}};
    for (const auto& c : cases) {
        SignalStore store;
        store.update(SignalId::WboValid, 0.0f, 1000);
        store.update(SignalId::WboStatus, c.status, 1000);
        store.update(SignalId::WboTempC, 520.0f, 1000);
        const LambdaSensorInfo info = classifyLambdaSensor(store.snapshot(1000));
        TEST_ASSERT_EQUAL(static_cast<int>(c.expect), static_cast<int>(info.state));
        TEST_ASSERT_TRUE(info.hasTemp);
        TEST_ASSERT_EQUAL_FLOAT(520.0f, info.tempC);
    }
}

void test_UT23_old_wbo_firmware_status_zero() {
    // 古い WBO ファームは正常な間ずっと 0 を送る
    const struct {
        float valid, heaterPct, tempC, expect;
    } cases[] = {{1.0f, 44.0f, 780.0f, 2.0f},   // λ 有効
                 {0.0f, 44.0f, 780.0f, 2.0f},   // 温まっているのに λ が無効
                 {0.0f, 60.0f, 400.0f, 1.0f},   // 加熱中
                 {0.0f, 3.0f, 30.0f, 0.0f},     // 本当の Preheat
                 {0.0f, 0.0f, 720.0f, 0.0f}};   // エンジン停止直後（ヒータ停止）
    for (const auto& c : cases) {
        SignalStore store;
        store.update(SignalId::WboStatus, 0.0f, 1000);
        store.update(SignalId::WboValid, c.valid, 1000);
        store.update(SignalId::WboHeaterPct, c.heaterPct, 1000);
        store.update(SignalId::WboTempC, c.tempC, 1000);
        float s = -1.0f;
        TEST_ASSERT_TRUE(effectiveWboStatus(store.snapshot(1000), s));
        TEST_ASSERT_EQUAL_FLOAT(c.expect, s);
        TEST_ASSERT_EQUAL(static_cast<int>(c.expect),
                          static_cast<int>(autoPagerInputFrom(store.snapshot(1000)).wboStatus));
    }
    SignalStore none;
    float s = 0.0f;
    TEST_ASSERT_FALSE(effectiveWboStatus(none.snapshot(1000), s));
}

void test_UT23_ecu_lambda_is_not_used() {
    // ECU の 0x207 の λ が有効でも、WBO が無効なら表示しない（DEC-11: 取得元を 1 つにする）
    SignalStore store;
    store.update(SignalId::Lambda1, 1.0f, 1000);
    store.update(SignalId::Lambda1Valid, 1.0f, 1000);
    store.update(SignalId::WboValid, 0.0f, 1000);
    store.update(SignalId::WboStatus, 1.0f, 1000);
    TEST_ASSERT_EQUAL(static_cast<int>(LambdaSensorState::WarmingUp),
                      static_cast<int>(classifyLambdaSensor(store.snapshot(1000)).state));
}

void test_UT23_invalid_lambda_hides_value_immediately() {
    // WBO が Valid = 0 を送ったら、WboLambda がまだ Stale の範囲でも古い値を表示に使わない（RSK-01）
    SignalStore store;
    DisplayFilter f;
    const Config cfg = defaultConfig();
    store.update(SignalId::WboLambda, 0.95f, 1000);
    store.update(SignalId::WboValid, 1.0f, 1000);
    TEST_ASSERT_TRUE(f.update(store.snapshot(1000), cfg).hasLambda);
    store.update(SignalId::WboValid, 0.0f, 1050);  // 次のフレームで Valid = 0（WboLambda は更新されない）
    store.update(SignalId::WboStatus, 1.0f, 1050);
    const DisplayValues v = f.update(store.snapshot(1050), cfg);
    TEST_ASSERT_FALSE(v.hasLambda);
    TEST_ASSERT_EQUAL(static_cast<int>(LambdaSensorState::WarmingUp), static_cast<int>(v.sensor.state));
}

// ---------------------------------------------------------------- UT-24 ユーザー設定（SWR-67 / SWD-14）

namespace {
bool hasBit(uint16_t mask, UserGroup g) {
    return (mask & (1u << static_cast<uint8_t>(g))) != 0;
}
}  // namespace

void test_UT24_nothing_set_keeps_defaults() {
    Config cfg               = defaultConfig();
    const Config def         = defaultConfig();
    const UserConfigResult r = applyUserConfig(cfg, UserConfig{});
    TEST_ASSERT_EQUAL_UINT16(0, r.appliedMask);
    TEST_ASSERT_EQUAL_UINT16(0, r.rejectedMask);
    TEST_ASSERT_EQUAL_UINT32(def.crc32, cfg.crc32);
    TEST_ASSERT_TRUE(validate(cfg));
}

void test_UT24_valid_values_are_applied() {
    Config cfg = defaultConfig();
    UserConfig u;
    u.showAfr                = {true, false};
    u.dialStyle              = {true, static_cast<uint8_t>(DialStyle::Ring)};
    u.brightness             = {true, 2};
    u.stoich                 = {true, 9.0f};   // E85 相当
    u.optimalMax             = {true, 1.05f};  // 1 つだけ指定。残りの境界は既定値
    u.egtWarnC               = {true, 800};
    u.egtDangerC             = {true, 900};
    u.canBitrateKbps         = {true, 1000};
    u.canBaseId              = {true, 0x300};
    u.ecuType                = {true, static_cast<uint8_t>(EcuType::Link)};  // SWR-104
    u.linkCanId              = {true, 1001};
    const UserConfigResult r = applyUserConfig(cfg, u);
    TEST_ASSERT_EQUAL_UINT16(0, r.rejectedMask);
    TEST_ASSERT_FALSE(cfg.showAfr);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DialStyle::Ring), cfg.dialStyle);
    TEST_ASSERT_EQUAL_UINT8(2, cfg.brightness);
    TEST_ASSERT_EQUAL_FLOAT(9.0f, cfg.stoich);
    TEST_ASSERT_EQUAL_FLOAT(1.05f, cfg.zones.optimalMax);
    TEST_ASSERT_EQUAL_FLOAT(0.85f, cfg.zones.richMax);
    TEST_ASSERT_EQUAL_UINT16(800, cfg.egt.warnC);
    TEST_ASSERT_EQUAL_UINT16(900, cfg.egt.dangerC);
    TEST_ASSERT_EQUAL_UINT16(1000, cfg.canBitrateKbps);
    TEST_ASSERT_EQUAL_UINT16(0x300, cfg.canBaseId);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EcuType::Link), cfg.ecuType);
    TEST_ASSERT_EQUAL_UINT16(1001, cfg.linkCanId);
    for (uint8_t g = 0; g < static_cast<uint8_t>(UserGroup::Count); ++g) {
        TEST_ASSERT_TRUE(hasBit(r.appliedMask, static_cast<UserGroup>(g)));
    }
    TEST_ASSERT_TRUE(validate(cfg));
}

void test_UT24_out_of_range_group_keeps_default() {
    Config cfg = defaultConfig();
    UserConfig u;
    u.brightness             = {true, 9};      // 1-5 の外
    u.canBitrateKbps         = {true, 300};    // 250 / 500 / 1000 以外
    u.showAfr                = {true, false};  // これは正しい
    u.ecuType                = {true, 7};      // SWR-104: 種類の外
    u.linkCanId              = {true, 0x800};  // 11 bit の外
    const UserConfigResult r = applyUserConfig(cfg, u);
    TEST_ASSERT_TRUE(hasBit(r.rejectedMask, UserGroup::Brightness));
    TEST_ASSERT_TRUE(hasBit(r.rejectedMask, UserGroup::CanBitrate));
    TEST_ASSERT_TRUE(hasBit(r.rejectedMask, UserGroup::EcuType));
    TEST_ASSERT_TRUE(hasBit(r.rejectedMask, UserGroup::LinkCanId));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EcuType::Rusefi), cfg.ecuType);
    TEST_ASSERT_TRUE(hasBit(r.appliedMask, UserGroup::ShowAfr));
    TEST_ASSERT_EQUAL_UINT8(defaultConfig().brightness, cfg.brightness);
    TEST_ASSERT_EQUAL_UINT16(defaultConfig().canBitrateKbps, cfg.canBitrateKbps);
    TEST_ASSERT_FALSE(cfg.showAfr);
    TEST_ASSERT_TRUE(validate(cfg));
}

void test_UT24_non_monotonic_zones_rejected_as_a_whole() {
    Config cfg = defaultConfig();
    UserConfig u;
    u.richHeavyMax           = {true, 0.80f};  // これ単独なら正しい
    u.richMax                = {true, 1.20f};  // optimalMax (1.03) を越えて単調性を破る
    const UserConfigResult r = applyUserConfig(cfg, u);
    TEST_ASSERT_TRUE(hasBit(r.rejectedMask, UserGroup::Zones));
    TEST_ASSERT_EQUAL_FLOAT(0.75f, cfg.zones.richHeavyMax);  // 組ごと戻る
    TEST_ASSERT_EQUAL_FLOAT(0.85f, cfg.zones.richMax);
    TEST_ASSERT_TRUE(validate(cfg));
}

void test_UT24_egt_warn_above_danger_rejected() {
    Config cfg = defaultConfig();
    UserConfig u;
    u.egtWarnC               = {true, 950};  // 既定の危険 920 より上
    const UserConfigResult r = applyUserConfig(cfg, u);
    TEST_ASSERT_TRUE(hasBit(r.rejectedMask, UserGroup::Egt));
    TEST_ASSERT_EQUAL_UINT16(850, cfg.egt.warnC);
    TEST_ASSERT_TRUE(validate(cfg));
}

// ---------------------------------------------------------------- UT-25 λ センサの状態の文字（SWR-51 /
// SWR-68）

namespace {
std::string sensorText(LambdaSensorState st, bool hasTemp, float tempC, const char* deg = kDegCUtf8) {
    char buf[32];
    formatSensorStatus(buf, sizeof(buf), LambdaSensorInfo{st, hasTemp, tempC}, deg);
    return std::string(buf);
}
}  // namespace

void test_UT25_texts_match_hmi_spec() {
    TEST_ASSERT_EQUAL_STRING("", sensorText(LambdaSensorState::Ok, false, 0).c_str());
    TEST_ASSERT_EQUAL_STRING("NO SIGNAL", sensorText(LambdaSensorState::NoSignal, false, 0).c_str());
    TEST_ASSERT_EQUAL_STRING("SENSOR OFF", sensorText(LambdaSensorState::SensorOff, true, 25).c_str());
    TEST_ASSERT_EQUAL_STRING("NO WBO DATA", sensorText(LambdaSensorState::NoWbo, false, 0).c_str());
    TEST_ASSERT_EQUAL_STRING("SENSOR FAULT: NO HEAT",
                             sensorText(LambdaSensorState::FaultNoHeat, false, 0).c_str());
    TEST_ASSERT_EQUAL_STRING("SENSOR FAULT: OVERHEAT",
                             sensorText(LambdaSensorState::FaultOverheat, true, 1100).c_str());
    TEST_ASSERT_EQUAL_STRING("SENSOR FAULT: UNDERHEAT",
                             sensorText(LambdaSensorState::FaultUnderheat, true, 500).c_str());
}

void test_UT25_temperature_and_degree_suffix() {
    // UTF-8 の度記号（LCD-2.1 / LVGL）と ASCII の C（M5Dial / M5GFX）
    TEST_ASSERT_EQUAL_STRING(
        "WARMING UP 512\xC2\xB0"
        "C",
        sensorText(LambdaSensorState::WarmingUp, true, 511.6f).c_str());
    TEST_ASSERT_EQUAL_STRING("WARMING UP 512C",
                             sensorText(LambdaSensorState::WarmingUp, true, 511.6f, kDegCAscii).c_str());
    TEST_ASSERT_EQUAL_STRING("SENSOR CHECK 780C",
                             sensorText(LambdaSensorState::Check, true, 780.0f, kDegCAscii).c_str());
    // 温度が無いときは数字を出さない
    TEST_ASSERT_EQUAL_STRING("WARMING UP",
                             sensorText(LambdaSensorState::WarmingUp, false, 0, kDegCAscii).c_str());
    TEST_ASSERT_EQUAL_STRING("SENSOR CHECK", sensorText(LambdaSensorState::Check, false, 0).c_str());
}

void test_UT25_small_buffer_does_not_overflow() {
    char buf[8];
    std::memset(buf, 'x', sizeof(buf));
    formatSensorStatus(buf, sizeof(buf), LambdaSensorInfo{LambdaSensorState::FaultUnderheat, false, 0});
    TEST_ASSERT_EQUAL_STRING("SENSOR ", buf);  // 7 文字 + 終端で切れる
    formatSensorStatus(nullptr, 0, LambdaSensorInfo{LambdaSensorState::NoSignal, false, 0});  // 落ちないこと
}

// ---------------------------------------------------------------- UT-27 実走デモ（SWR-100 / DriveSim）
namespace {
/// 50 ms 刻みで untilMs まで進める（実機の simTask と同じ周期）
DriveOutput runTo(DriveSim& sim, uint32_t untilMs) {
    DriveOutput o = sim.step(0);
    while (sim.timeMs() + 50 <= untilMs) {
        o = sim.step(50);
    }
    return o;
}
}  // namespace

void test_UT27_start_sequence() {
    DriveSim sim;
    DriveOutput o = sim.step(0);  // キー ON
    TEST_ASSERT_FALSE(o.engineRunning);
    TEST_ASSERT_EQUAL_FLOAT(0.0f, o.rpm);
    TEST_ASSERT_FALSE(o.wboValid);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 12.5f, o.battV);

    o = runTo(sim, 3000);  // クランキング: 電圧が下がる
    TEST_ASSERT_FALSE(o.engineRunning);
    TEST_ASSERT_TRUE(o.rpm > 100.0f);
    TEST_ASSERT_TRUE(o.battV < 11.5f);

    o = runTo(sim, 6000);  // 始動後: 充電電圧、λ はまだ加熱中
    TEST_ASSERT_TRUE(o.engineRunning);
    TEST_ASSERT_TRUE(o.battV > 13.5f);
    TEST_ASSERT_FALSE(o.wboValid);
    TEST_ASSERT_TRUE(o.iscvPct > 30.0f);  // 冷間はアイドル制御弁を大きく開く

    o = runTo(sim, 20000);  // 暖機後のアイドル: λ 有効、水温が上がっている
    TEST_ASSERT_TRUE(o.wboValid);
    TEST_ASSERT_TRUE(o.cltC > 40.0f);
    TEST_ASSERT_FLOAT_WITHIN(0.02f, 1.0f, o.lambda);
}

void test_UT27_drive_and_loop() {
    DriveSim sim;
    DriveOutput o = runTo(sim, 37000);  // 3 速 全開
    TEST_ASSERT_TRUE(o.rpm > 6500.0f);
    TEST_ASSERT_FLOAT_WITHIN(0.5f, 100.0f, o.tpsPct);
    TEST_ASSERT_TRUE(o.speedKmh > 120.0f);
    TEST_ASSERT_TRUE(o.egtC > 500.0f);
    TEST_ASSERT_TRUE(o.lambda < 0.85f);  // 全開は濃い

    o = runTo(sim, 38000);  // 燃料カット: 噴射 0、薄い
    TEST_ASSERT_EQUAL_FLOAT(0.0f, o.injPulseMs);
    TEST_ASSERT_TRUE(o.lambda > 1.3f);

    // 全区間で値が範囲内（デューティ 100 % 未満、油圧は回転とともに）
    DriveSim s2;
    float maxDuty = 0.0f;
    for (uint32_t t = 0; t < 2 * DriveSim::kEndMs; t += 50) {
        const DriveOutput d = s2.step(50);
        TEST_ASSERT_TRUE(d.injDutyPct >= 0.0f && d.injDutyPct < 100.0f);
        TEST_ASSERT_TRUE(d.cltC >= 20.0f && d.cltC < 110.0f);
        if (d.engineRunning) {
            TEST_ASSERT_TRUE(d.oilPressKpa > 50.0f);
        }
        maxDuty = d.injDutyPct > maxDuty ? d.injDutyPct : maxDuty;
    }
    TEST_ASSERT_TRUE(maxDuty > 50.0f);

    // 最後まで行くと暖機後のアイドルへ戻る（冷えた状態からやり直さない）
    TEST_ASSERT_TRUE(s2.timeMs() >= DriveSim::kLoopStartMs && s2.timeMs() <= DriveSim::kEndMs);
    const DriveOutput after = s2.step(0);
    TEST_ASSERT_TRUE(after.wboValid);
    TEST_ASSERT_TRUE(after.cltC > 70.0f);
}

void test_UT27_hold_and_seek() {
    DriveSim sim;
    const DriveOutput a = runTo(sim, 30000);
    const DriveOutput b = sim.step(0);  // 停止中は同じ値
    TEST_ASSERT_EQUAL_FLOAT(a.rpm, b.rpm);
    TEST_ASSERT_EQUAL_FLOAT(a.cltC, b.cltC);
    sim.seek(0.0f);
    TEST_ASSERT_EQUAL_UINT32(0, sim.timeMs());
    sim.seek(1.0f);
    TEST_ASSERT_EQUAL_UINT32(DriveSim::kEndMs, sim.timeMs());
}


// ---------------------------------------------------------------- UT-28 走行距離（SWR-106 / DistanceMeter）
void test_UT28_integrates_speed() {
    DistanceMeter d;
    for (int i = 0; i < 36000 / 25; ++i) {  // 100 km/h で 36 秒（UI と同じ 25 ms 周期）
        d.update(true, 100.0f, 25);
    }
    TEST_ASSERT_UINT32_WITHIN(2, 1000, d.odoM());
    TEST_ASSERT_UINT32_WITHIN(2, 1000, d.tripM());
}

void test_UT28_lost_speed_and_dt_cap() {
    DistanceMeter d;
    d.update(false, 100.0f, 1000);  // 車速なし: 増えない
    TEST_ASSERT_EQUAL_UINT32(0, d.odoM());
    d.update(true, 36.0f, 5000);  // 10 m/s。5 秒止まっていても 1 秒分だけ
    TEST_ASSERT_EQUAL_UINT32(10, d.odoM());
}

void test_UT28_large_odo_keeps_small_steps() {
    DistanceMeter d;
    d.restore(199999000u, 0);  // 199,999 km
    for (int i = 0; i < 400; ++i) {
        d.update(true, 36.0f, 25);  // 0.25 m ずつ、計 100 m
    }
    TEST_ASSERT_UINT32_WITHIN(1, 199999100u, d.odoM());
}

void test_UT28_trip_reset_and_save_rules() {
    DistanceMeter d;
    d.restore(5000, 2500);
    TEST_ASSERT_FALSE(d.shouldSave());
    d.resetTrip();
    TEST_ASSERT_EQUAL_UINT32(0, d.tripM());
    TEST_ASSERT_EQUAL_UINT32(5000, d.odoM());  // オドは変わらない
    TEST_ASSERT_FALSE(d.shouldSave());         // トリップは保存しないので書き込まない

    for (int i = 0; i < 40; ++i) {
        d.update(true, 36.0f, 1000);  // 400 m
    }
    TEST_ASSERT_FALSE(d.shouldSave());
    for (int i = 0; i < 10; ++i) {
        d.update(true, 36.0f, 1000);  // 計 500 m
    }
    TEST_ASSERT_TRUE(d.shouldSave());
    d.markSaved();

    d.update(true, 36.0f, 1000);  // 10 m 走って停車
    d.update(true, 0.0f, 1000);
    TEST_ASSERT_FALSE(d.shouldSave());  // 停車 1 秒ではまだ
    d.update(true, 0.0f, 1000);
    TEST_ASSERT_TRUE(d.shouldSave());  // 停車 2 秒で保存
    d.markSaved();
    d.update(true, 0.0f, 5000);
    TEST_ASSERT_FALSE(d.shouldSave());  // 未保存が無ければ停車中も書かない
}

void test_UT28_seed_applied_only_when_changed() {
    DistanceMeter d;
    d.restore(1234567, 100);
    TEST_ASSERT_FALSE(d.applySeed(120000, 120000));  // 前回と同じ値: そのまま
    TEST_ASSERT_EQUAL_UINT32(1234567, d.odoM());
    TEST_ASSERT_TRUE(d.applySeed(130000, 120000));  // 値を変えた: 入れ直す
    TEST_ASSERT_EQUAL_UINT32(130000000u, d.odoM());
    TEST_ASSERT_EQUAL_UINT32(100, d.tripM());  // トリップは触らない
    TEST_ASSERT_TRUE(d.shouldSave());
}

// ---------------------------------------------------------------- UT-30
// SWR-109 / SWR-110: M5Dial のページ巡回と自動表示（DOC-23 §8.3 / §8.4）
namespace {
constexpr uint32_t kSec = 1000;

AutoPagerInput idleIn() {
    AutoPagerInput in;
    in.hasIat       = true;
    in.iatC         = 30.0f;
    in.hasClt       = true;
    in.cltC         = 85.0f;
    in.hasBatt      = true;
    in.battV        = 14.0f;
    in.hasWboStatus = true;
    in.wboStatus    = 2;  // RunningClosedLoop
    in.lambdaValid  = true;
    return in;
}

AutoPagerInput runningIn() {
    AutoPagerInput in = idleIn();
    in.hasRpm         = true;
    in.rpm            = 900.0f;
    return in;
}

/// from から to まで 100 ms ごとに同じ入力で update する
void runFor(AutoPager& p, uint32_t fromMs, uint32_t toMs, const AutoPagerInput& in) {
    for (uint32_t t = fromMs; t <= toMs; t += 100) {
        p.update(t, in);
    }
}
}  // namespace

void test_UT30_rotation_and_heat_unlock() {
    AutoPager p;
    PageId list[kPageCount];
    TEST_ASSERT_EQUAL(8, static_cast<int>(p.rotation(list, kPageCount)));
    TEST_ASSERT_EQUAL(static_cast<int>(PageId::FuelUse), static_cast<int>(list[0]));
    TEST_ASSERT_EQUAL(static_cast<int>(PageId::IdleCtrl), static_cast<int>(list[5]));
    TEST_ASSERT_EQUAL(static_cast<int>(PageId::Wbo), static_cast<int>(list[6]));
    TEST_ASSERT_EQUAL(static_cast<int>(PageId::Lambda), static_cast<int>(list[7]));
    TEST_ASSERT_EQUAL(-1, p.rotationIndex(PageId::Start));
    TEST_ASSERT_EQUAL(-1, p.rotationIndex(PageId::Heat));

    // ダイヤルで巡回（端は反対側へつながる）
    runFor(p, 0, 0, idleIn());
    p.onDial(-1);
    TEST_ASSERT_EQUAL(static_cast<int>(PageId::Lambda), static_cast<int>(p.page()));
    p.onDial(2);
    TEST_ASSERT_EQUAL(static_cast<int>(PageId::ClosedLoop), static_cast<int>(p.page()));

    // HEAT が一度出たら巡回に入る（WBO の手前）
    AutoPagerInput hot = idleIn();
    hot.iatC           = 55.0f;
    runFor(p, 100, 10 * kSec + 100, hot);
    TEST_ASSERT_EQUAL(static_cast<int>(PageId::Heat), static_cast<int>(p.page()));
    TEST_ASSERT_TRUE(p.heatUnlocked());
    TEST_ASSERT_EQUAL(9, static_cast<int>(p.rotation(list, kPageCount)));
    TEST_ASSERT_EQUAL(6, p.rotationIndex(PageId::Heat));
}

void test_UT30_start_page_for_60s() {
    AutoPager p;
    runFor(p, 0, 0, idleIn());
    TEST_ASSERT_EQUAL(static_cast<int>(PageId::FuelUse), static_cast<int>(p.page()));
    runFor(p, 1 * kSec, 60 * kSec, runningIn());  // 1 s で始動
    TEST_ASSERT_EQUAL(static_cast<int>(PageId::Start), static_cast<int>(p.page()));
    TEST_ASSERT_TRUE(p.autoShown());
    TEST_ASSERT_EQUAL_UINT32(59 * kSec, p.sinceStartMs(60 * kSec));
    runFor(p, 60 * kSec + 100, 61 * kSec, runningIn());
    TEST_ASSERT_EQUAL(static_cast<int>(PageId::FuelUse), static_cast<int>(p.page()));

    // エンストして再始動すれば、また 60 秒出る
    runFor(p, 62 * kSec, 63 * kSec, idleIn());
    TEST_ASSERT_FALSE(p.running());
    runFor(p, 64 * kSec, 65 * kSec, runningIn());
    TEST_ASSERT_EQUAL(static_cast<int>(PageId::Start), static_cast<int>(p.page()));
}

void test_UT30_dial_cancels_start() {
    AutoPager p;
    runFor(p, 0, 10 * kSec, runningIn());
    TEST_ASSERT_EQUAL(static_cast<int>(PageId::Start), static_cast<int>(p.page()));
    // START は巡回に入っていないので、自動表示の前のページ（FUEL USE）から 1 つ進む
    p.onDial(1);
    TEST_ASSERT_EQUAL(static_cast<int>(PageId::ClosedLoop), static_cast<int>(p.page()));
    runFor(p, 10 * kSec + 100, 30 * kSec, runningIn());
    TEST_ASSERT_EQUAL(static_cast<int>(PageId::ClosedLoop), static_cast<int>(p.page()));
}

void test_UT30_wbo_fault_overrides_start() {
    AutoPager p;
    AutoPagerInput fault = runningIn();
    fault.wboStatus      = 4;  // SensorOverheat
    runFor(p, 0, 5 * kSec, fault);
    TEST_ASSERT_EQUAL(static_cast<int>(PageId::Wbo), static_cast<int>(p.page()));
    runFor(p, 5 * kSec + 100, 6 * kSec, runningIn());  // 故障が消えたら START に戻る
    TEST_ASSERT_EQUAL(static_cast<int>(PageId::Start), static_cast<int>(p.page()));
}

void test_UT30_lambda_invalid_shows_wbo() {
    AutoPager p;
    runFor(p, 0, 61 * kSec, runningIn());  // START が終わるまで回す
    TEST_ASSERT_EQUAL(static_cast<int>(PageId::FuelUse), static_cast<int>(p.page()));

    // 加熱中（Warmup）の無効は数えない
    AutoPagerInput warm = runningIn();
    warm.lambdaValid    = false;
    warm.wboStatus      = 1;
    runFor(p, 61 * kSec + 100, 90 * kSec, warm);
    TEST_ASSERT_EQUAL(static_cast<int>(PageId::FuelUse), static_cast<int>(p.page()));

    // 加熱中でない無効が 10 秒続くと WBO
    AutoPagerInput bad = runningIn();
    bad.lambdaValid    = false;
    runFor(p, 90 * kSec + 100, 99 * kSec, bad);
    TEST_ASSERT_EQUAL(static_cast<int>(PageId::FuelUse), static_cast<int>(p.page()));
    runFor(p, 99 * kSec + 100, 100 * kSec + 100, bad);
    TEST_ASSERT_EQUAL(static_cast<int>(PageId::Wbo), static_cast<int>(p.page()));

    // 有効が 10 秒続くまで出したまま
    runFor(p, 101 * kSec, 110 * kSec, runningIn());
    TEST_ASSERT_EQUAL(static_cast<int>(PageId::Wbo), static_cast<int>(p.page()));
    runFor(p, 110 * kSec + 100, 111 * kSec, runningIn());
    TEST_ASSERT_EQUAL(static_cast<int>(PageId::FuelUse), static_cast<int>(p.page()));
}

void test_UT30_heat_conditions_and_hold() {
    AutoPager p;
    runFor(p, 0, 0, idleIn());
    p.onDial(2);  // CORR を見ている
    TEST_ASSERT_EQUAL(static_cast<int>(PageId::Corr), static_cast<int>(p.page()));

    // 水温 100 C が 10 秒続いて HEAT
    AutoPagerInput hot = idleIn();
    hot.cltC           = 101.0f;
    runFor(p, 100, 9 * kSec, hot);
    TEST_ASSERT_EQUAL(static_cast<int>(PageId::Corr), static_cast<int>(p.page()));
    runFor(p, 9 * kSec + 100, 10 * kSec + 100, hot);
    TEST_ASSERT_EQUAL(static_cast<int>(PageId::Heat), static_cast<int>(p.page()));

    // 98 C（戻る値より上）では平常に戻らない
    AutoPagerInput warm = idleIn();
    warm.cltC           = 98.0f;
    runFor(p, 11 * kSec, 60 * kSec, warm);
    TEST_ASSERT_EQUAL(static_cast<int>(PageId::Heat), static_cast<int>(p.page()));

    // 平常に戻って（最後に高かったのは 60 s）30 秒で、前に見ていたページへ戻る
    runFor(p, 61 * kSec, 89 * kSec + 900, idleIn());
    TEST_ASSERT_EQUAL(static_cast<int>(PageId::Heat), static_cast<int>(p.page()));
    runFor(p, 91 * kSec, 92 * kSec, idleIn());
    TEST_ASSERT_EQUAL(static_cast<int>(PageId::Corr), static_cast<int>(p.page()));
}

void test_UT30_heat_fan_and_battery() {
    // ファン ON が 180 秒
    AutoPager p;
    AutoPagerInput fan = idleIn();
    fan.fanOn          = true;
    runFor(p, 0, 179 * kSec, fan);
    TEST_ASSERT_EQUAL(static_cast<int>(PageId::FuelUse), static_cast<int>(p.page()));
    runFor(p, 179 * kSec + 100, 180 * kSec + 100, fan);
    TEST_ASSERT_EQUAL(static_cast<int>(PageId::Heat), static_cast<int>(p.page()));

    // 回転中の電圧低下 5 秒。START の 60 秒が優先で、その後に HEAT
    AutoPager q;
    AutoPagerInput low = runningIn();
    low.battV          = 12.0f;
    runFor(q, 0, 30 * kSec, low);
    TEST_ASSERT_EQUAL(static_cast<int>(PageId::Start), static_cast<int>(q.page()));
    runFor(q, 30 * kSec + 100, 61 * kSec, low);
    TEST_ASSERT_EQUAL(static_cast<int>(PageId::Heat), static_cast<int>(q.page()));

    // 停止中の電圧低下では出ない
    AutoPager r;
    AutoPagerInput off = idleIn();
    off.battV          = 12.0f;
    runFor(r, 0, 20 * kSec, off);
    TEST_ASSERT_EQUAL(static_cast<int>(PageId::FuelUse), static_cast<int>(r.page()));
}

void test_UT30_dial_cancels_heat_until_normal() {
    AutoPager p;
    AutoPagerInput hot = idleIn();
    hot.iatC           = 55.0f;
    runFor(p, 0, 11 * kSec, hot);
    TEST_ASSERT_EQUAL(static_cast<int>(PageId::Heat), static_cast<int>(p.page()));

    // 回すと取り消し。HEAT は巡回に入ったので、HEAT から 1 つ進んで WBO
    p.onDial(1);
    TEST_ASSERT_EQUAL(static_cast<int>(PageId::Wbo), static_cast<int>(p.page()));
    runFor(p, 11 * kSec + 100, 40 * kSec, hot);
    TEST_ASSERT_EQUAL(static_cast<int>(PageId::Wbo), static_cast<int>(p.page()));

    // 平常に戻っても保持時間の間は出ない
    runFor(p, 41 * kSec, 60 * kSec, idleIn());
    TEST_ASSERT_EQUAL(static_cast<int>(PageId::Wbo), static_cast<int>(p.page()));
    // 平常に戻りきった（41 s から 30 s）あとに再び成立すれば出る
    runFor(p, 60 * kSec + 100, 72 * kSec, idleIn());
    runFor(p, 72 * kSec + 100, 83 * kSec, hot);
    TEST_ASSERT_EQUAL(static_cast<int>(PageId::Heat), static_cast<int>(p.page()));

    // ダイヤルで HEAT を選べる
    p.onDial(1);  // 取り消して WBO へ
    p.onDial(-1);
    TEST_ASSERT_EQUAL(static_cast<int>(PageId::Heat), static_cast<int>(p.page()));
    TEST_ASSERT_FALSE(p.autoShown());
}

void test_UT30_gauge_value_formats() {
    SignalStore st;
    st.update(SignalId::Dfco, 1.0f, 1000);
    st.update(SignalId::WboStatus, 1.0f, 1000);
    st.update(SignalId::TargetLambda, 1.0f, 1000);
    st.update(SignalId::StatusFlags, static_cast<float>(status_bit::kFan1), 1000);
    const Snapshot s = st.snapshot(1100);
    char buf[16];
    GaugeContext ctx;
    ctx.stoich = 14.7f;

    const GaugePage& cl = gaugePage(PageId::ClosedLoop);
    GaugeValue v        = formatGaugeValue(buf, sizeof(buf), s, cl.items[3], ctx);  // DFCO
    TEST_ASSERT_TRUE(v.isText);
    TEST_ASSERT_EQUAL_STRING("ON", buf);
    formatGaugeValue(buf, sizeof(buf), s, cl.items[0], ctx);  // TGT
    TEST_ASSERT_EQUAL_STRING("14.7", buf);
    TEST_ASSERT_EQUAL_STRING("AFR", gaugeUnit(cl.items[0], ctx));
    ctx.showAfr = false;
    formatGaugeValue(buf, sizeof(buf), s, cl.items[0], ctx);
    TEST_ASSERT_EQUAL_STRING("1.000", buf);
    v = formatGaugeValue(buf, sizeof(buf), s, cl.items[2], ctx);  // STFT は届いていない
    TEST_ASSERT_FALSE(v.has);
    TEST_ASSERT_EQUAL_STRING("--", buf);

    formatGaugeValue(buf, sizeof(buf), s, gaugePage(PageId::Wbo).items[0], ctx);
    TEST_ASSERT_EQUAL_STRING("WARM", buf);
    formatGaugeValue(buf, sizeof(buf), s, gaugePage(PageId::Heat).items[1], ctx);  // FAN
    TEST_ASSERT_EQUAL_STRING("ON", buf);

    // SINCE は回転中だけ
    // IGN CALC は「マップ値 → 補正 → 最終値」の順に並べる
    const GaugePage& ign = gaugePage(PageId::IgnCalc);
    TEST_ASSERT_TRUE(ign.items[0].id == SignalId::BaseIgnAdv);
    TEST_ASSERT_TRUE(ign.items[1].id == SignalId::CltIgnAdj);
    TEST_ASSERT_TRUE(ign.items[2].id == SignalId::IatIgnAdj);
    TEST_ASSERT_TRUE(ign.items[3].id == SignalId::IgnitionTiming);
    const GaugeItem& since = gaugePage(PageId::Start).items[0];
    v                      = formatGaugeValue(buf, sizeof(buf), s, since, ctx);
    TEST_ASSERT_FALSE(v.has);
    ctx.running     = true;
    ctx.sinceStartS = 42;
    formatGaugeValue(buf, sizeof(buf), s, since, ctx);
    TEST_ASSERT_EQUAL_STRING("42", buf);
    // START の空気量は、始動後に下がっていくバルブ開度そのものを出す
    TEST_ASSERT_TRUE(gaugePage(PageId::Start).items[3].id == SignalId::IdlePosition);
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_UT05_zone_boundaries_exact);
    RUN_TEST(test_UT05_float_and_fixed_point_agree);
    RUN_TEST(test_UT05_custom_zones_applied);
    RUN_TEST(test_UT05_ring_ratio_clamped);
    RUN_TEST(test_UT06_lambda_to_afr);
    RUN_TEST(test_UT06_round_trip);
    RUN_TEST(test_UT06_zero_stoich_is_safe);
    RUN_TEST(test_UT07_egt_levels);
    RUN_TEST(test_UT07_custom_thresholds);
    RUN_TEST(test_UT08_freshness_thresholds);
    RUN_TEST(test_UT08_never_received_is_lost);
    RUN_TEST(test_UT08_lost_signal_must_not_leak_stale_value);
    RUN_TEST(test_UT08_snapshot_is_per_signal);
    RUN_TEST(test_UT08_status_bit_helper);
    RUN_TEST(test_UT09_invalid_values_rejected_before_store);
    RUN_TEST(test_UT11_lpf_step_response);
    RUN_TEST(test_UT11_lpf_zero_dt_holds_value);
    RUN_TEST(test_UT11_lpf_reset_jumps_immediately);
    RUN_TEST(test_UT11_lpf_first_update_seeds_value);
    RUN_TEST(test_UT12_chatter_is_ignored);
    RUN_TEST(test_UT12_short_press);
    RUN_TEST(test_UT12_between_short_and_long_yields_nothing);
    RUN_TEST(test_UT12_long_press_fires_once_before_release);
    RUN_TEST(test_UT13_default_config_is_valid);
    RUN_TEST(test_UT13_crc_is_independent_of_padding);
    RUN_TEST(test_UT13_every_field_affects_crc);
    RUN_TEST(test_UT13_crc_mismatch_detected);
    RUN_TEST(test_UT13_version_mismatch_detected);
    RUN_TEST(test_UT13_monotonic_violation_rejected);
    RUN_TEST(test_UT13_range_violations_rejected);
    RUN_TEST(test_UT14_millis_wraparound);
    RUN_TEST(test_UT15_no_false_lost_even_when_reader_starves);
    RUN_TEST(test_UT15_snapshot_succeeds_under_realistic_load);
    RUN_TEST(test_UT15_snapshot_is_not_torn);
    RUN_TEST(test_UT16_future_timestamp_is_not_lost);
    RUN_TEST(test_UT16_future_timestamp_across_wraparound);
    RUN_TEST(test_UT17_ratio_to_angle_clamps);
    RUN_TEST(test_UT17_sector_bounds_contain_every_arc_point);
    RUN_TEST(test_UT17_small_change_is_a_small_area);
    RUN_TEST(test_UT17_negative_sweep_is_normalised);
    RUN_TEST(test_UT18_sweep_stays_in_range_and_reaches_both_ends);
    RUN_TEST(test_UT18_sweep_visits_every_zone);
    RUN_TEST(test_UT18_egt_is_quantised_like_rusefi);
    RUN_TEST(test_UT18_seek_and_hold);
    RUN_TEST(test_UT18_sweep_survives_huge_dt);
    RUN_TEST(test_UT19_brightness_table);
    RUN_TEST(test_UT19_egt_blink_is_2hz);
    RUN_TEST(test_UT20_needle_segments_contain_the_needle);
    RUN_TEST(test_UT20_segments_are_smaller_than_whole_bounds);
    RUN_TEST(test_UT21_lost_gives_no_value);
    RUN_TEST(test_UT21_recovery_does_not_glide_from_old_value);
    RUN_TEST(test_UT21_lpf_and_stale_and_levels);
    RUN_TEST(test_UT21_missing_values_and_oil_pressure_unit);
    RUN_TEST(test_UT23_no_wbo_frames);
    RUN_TEST(test_UT23_valid_lambda_is_ok);
    RUN_TEST(test_UT23_wbo_states_with_temperature);
    RUN_TEST(test_UT23_old_wbo_firmware_status_zero);
    RUN_TEST(test_UT23_ecu_lambda_is_not_used);
    RUN_TEST(test_UT23_invalid_lambda_hides_value_immediately);
    RUN_TEST(test_UT24_nothing_set_keeps_defaults);
    RUN_TEST(test_UT24_valid_values_are_applied);
    RUN_TEST(test_UT24_out_of_range_group_keeps_default);
    RUN_TEST(test_UT24_non_monotonic_zones_rejected_as_a_whole);
    RUN_TEST(test_UT24_egt_warn_above_danger_rejected);
    RUN_TEST(test_UT25_texts_match_hmi_spec);
    RUN_TEST(test_UT25_temperature_and_degree_suffix);
    RUN_TEST(test_UT25_small_buffer_does_not_overflow);
    RUN_TEST(test_UT27_start_sequence);
    RUN_TEST(test_UT27_drive_and_loop);
    RUN_TEST(test_UT27_hold_and_seek);
    RUN_TEST(test_UT28_integrates_speed);
    RUN_TEST(test_UT28_lost_speed_and_dt_cap);
    RUN_TEST(test_UT28_large_odo_keeps_small_steps);
    RUN_TEST(test_UT28_trip_reset_and_save_rules);
    RUN_TEST(test_UT28_seed_applied_only_when_changed);
    RUN_TEST(test_UT30_rotation_and_heat_unlock);
    RUN_TEST(test_UT30_start_page_for_60s);
    RUN_TEST(test_UT30_dial_cancels_start);
    RUN_TEST(test_UT30_wbo_fault_overrides_start);
    RUN_TEST(test_UT30_lambda_invalid_shows_wbo);
    RUN_TEST(test_UT30_heat_conditions_and_hold);
    RUN_TEST(test_UT30_heat_fan_and_battery);
    RUN_TEST(test_UT30_dial_cancels_heat_until_normal);
    RUN_TEST(test_UT30_gauge_value_formats);
    return UNITY_END();
}
