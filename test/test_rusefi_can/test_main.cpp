// SWE.4 ユニット検証: rusEFI CAN デコーダ
// UT-01, UT-02, UT-03, UT-04, UT-10, UT-22, UT-29  (docs/30_test_strategy.md §2)
#include <unity.h>

#include "rusefi_decoder.h"
#include "signal_id.h"

using namespace cm;
using namespace cm::rusefi;

namespace {

constexpr uint32_t kBase = kDefaultBaseId;  // 0x200

/// デコード結果から特定の信号を取り出す。見つからなければ false。
bool find(const DecodeResult& r, SignalId id, float& out) {
    for (uint8_t i = 0; i < r.count; ++i) {
        if (r.signals[i].id == id) {
            out = r.signals[i].value;
            return true;
        }
    }
    return false;
}

void zero(uint8_t* d) {
    for (int i = 0; i < 8; ++i)
        d[i] = 0;
}

}  // namespace

void setUp() {}
void tearDown() {}

// ---------------------------------------------------------------- UT-01
// SWR-04 / SWR-05 / SYS-02: ベース ID からのオフセット解釈
void test_UT01_base_id_offset() {
    uint8_t d[8];
    zero(d);
    d[0] = 0x10;
    d[1] = 0x27;  // λ = 1.0000

    // 既定ベース 0x200 では 0x207 が Fueling3
    DecodeResult r = decodeFrame(kBase + kOffFueling3, d, 8, kBase);
    TEST_ASSERT_TRUE(r.accepted);
    float lam = 0.0f;
    TEST_ASSERT_TRUE(find(r, SignalId::Lambda1, lam));
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 1.0f, lam);

    // ベースを 0x300 に変えると 0x307 が Fueling3 になる
    r = decodeFrame(0x307, d, 8, 0x300);
    TEST_ASSERT_TRUE(r.accepted);
    TEST_ASSERT_TRUE(find(r, SignalId::Lambda1, lam));

    // 同じフレームでもベースが違えば受理されない
    r = decodeFrame(0x207, d, 8, 0x300);
    TEST_ASSERT_FALSE(r.accepted);
    TEST_ASSERT_EQUAL_UINT8(0, r.count);
}

void test_UT01_out_of_range_id_rejected() {
    uint8_t d[8];
    zero(d);

    TEST_ASSERT_FALSE(decodeFrame(0x100, d, 8, kBase).accepted);  // ベース未満
    TEST_ASSERT_FALSE(decodeFrame(0x1FF, d, 8, kBase).accepted);  // 境界の 1 つ下
    TEST_ASSERT_TRUE(decodeFrame(0x200, d, 8, kBase).accepted);   // 下端
    TEST_ASSERT_TRUE(decodeFrame(0x20B, d, 8, kBase).accepted);   // 上端 (BASE+11)
    TEST_ASSERT_FALSE(decodeFrame(0x20C, d, 8, kBase).accepted);  // BASE+12 は識別子が無ければ受理しない
    TEST_ASSERT_FALSE(decodeFrame(0x20D, d, 8, kBase).accepted);  // BASE+13 も識別子が無ければ受理しない
    TEST_ASSERT_FALSE(decodeFrame(0x20E, d, 8, kBase).accepted);  // BASE+14 も識別子が無ければ受理しない
    TEST_ASSERT_FALSE(decodeFrame(0x20F, d, 8, kBase).accepted);  // 上端の 1 つ上
    TEST_ASSERT_FALSE(decodeFrame(0x7E8, d, 8, kBase).accepted);  // OBD-II 応答は無視
}

// BASE+12: ECU の Lua が送る追加データ（燃費・ISCV・大気圧・dwell）
void test_user_extra_frame() {
    uint8_t d[8];
    zero(d);
    d[0] = 0x7B;  // 瞬間燃費 123 -> 12.3 km/L
    d[1] = 0x00;
    d[2] = 0xE7;  // 平均燃費 999 -> 99.9 km/L
    d[3] = 0x03;
    d[4] = 71;    // ISCV 35.5 %
    d[5] = 203;   // 大気圧 101.5 kPa
    d[6] = 60;    // dwell 3.00 ms
    d[7] = kUserExtraMagic;

    const DecodeResult r = decodeFrame(kBase + kOffUserExtra, d, 8, kBase);
    TEST_ASSERT_TRUE(r.accepted);
    float v = 0.0f;
    TEST_ASSERT_TRUE(find(r, SignalId::FuelEcoInstant, v));
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 12.3f, v);
    TEST_ASSERT_TRUE(find(r, SignalId::FuelEcoAvg, v));
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 99.9f, v);
    TEST_ASSERT_TRUE(find(r, SignalId::IdlePosition, v));
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 35.5f, v);
    TEST_ASSERT_TRUE(find(r, SignalId::Baro, v));
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 101.5f, v);
    TEST_ASSERT_TRUE(find(r, SignalId::DwellMs, v));
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 3.0f, v);

    // 大気圧 0（読めなかった）は信号として出さない
    d[5] = 0;
    TEST_ASSERT_FALSE(find(decodeFrame(kBase + kOffUserExtra, d, 8, kBase), SignalId::Baro, v));

    // 識別子が違うフレームは別の機器のものとして受理しない
    d[7] = 0x00;
    TEST_ASSERT_FALSE(decodeFrame(kBase + kOffUserExtra, d, 8, kBase).accepted);
}

// BASE+5 Fueling: 噴射パルス幅（byte4-5、int16 LE、1/300 ms）
void test_fueling_injector_pulse() {
    uint8_t d[8];
    zero(d);
    d[4] = 0x84;  // 900 -> 3.00 ms
    d[5] = 0x03;
    float v = 0.0f;
    TEST_ASSERT_TRUE(find(decodeFrame(kBase + kOffFueling, d, 8, kBase), SignalId::InjPulseMs, v));
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 3.0f, v);
}

// BASE+13: 噴射タイミング（int16 LE、0.1 deg。負の値がある）
void test_user_extra2_injection_timing() {
    uint8_t d[8];
    zero(d);
    d[0] = 0xF0;  // -3600 -> -360.0 deg
    d[1] = 0xF1;
    d[7] = kUserExtra2Magic;
    float v = 0.0f;
    TEST_ASSERT_TRUE(find(decodeFrame(kBase + kOffUserExtra2, d, 8, kBase), SignalId::InjTiming, v));
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, -360.0f, v);
}

void test_UT01_extended_id_uses_same_arithmetic() {
    // 29bit 拡張 ID でも「生の ID - baseId」で同じ解釈になる (SWR-05)
    uint8_t d[8];
    zero(d);
    d[0] = 0xA9;  // EGT1 = 845 degC

    const uint32_t extBase = 0x1FFFF000;
    DecodeResult r         = decodeFrame(extBase + kOffEgts, d, 8, extBase);
    TEST_ASSERT_TRUE(r.accepted);
    float egt = 0.0f;
    TEST_ASSERT_TRUE(find(r, SignalId::Egt1, egt));
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 845.0f, egt);
}

// ---------------------------------------------------------------- UT-02
// SWR-07 / SYS-03: λ デコード
void test_UT02_lambda_decode() {
    uint8_t d[8];
    zero(d);

    // raw 10000 (0x2710) -> λ 1.0000
    d[0]      = 0x10;
    d[1]      = 0x27;
    float lam = 0.0f;
    TEST_ASSERT_TRUE(find(decodeFrame(0x207, d, 8, kBase), SignalId::Lambda1, lam));
    TEST_ASSERT_FLOAT_WITHIN(1e-5f, 1.0000f, lam);

    // raw 8500 (0x2134) -> λ 0.8500
    d[0] = 0x34;
    d[1] = 0x21;
    TEST_ASSERT_TRUE(find(decodeFrame(0x207, d, 8, kBase), SignalId::Lambda1, lam));
    TEST_ASSERT_FLOAT_WITHIN(1e-5f, 0.8500f, lam);
}

void test_UT02_lambda_is_little_endian() {
    // バイト順を取り違えていれば必ず落ちるケース
    uint8_t d[8];
    zero(d);
    d[0]      = 0x00;
    d[1]      = 0x27;  // LE: 0x2700 = 9984 -> 0.9984  /  BE なら 0x0027 = 39 -> 0.0039
    float lam = 0.0f;
    TEST_ASSERT_TRUE(find(decodeFrame(0x207, d, 8, kBase), SignalId::Lambda1, lam));
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.9984f, lam);
}

void test_UT02_lambda_validity() {
    // SYS-42: rusEFI は未構成センサに 0 を送る。表示してはならない。
    TEST_ASSERT_FALSE(isLambdaValid(0.0f));
    TEST_ASSERT_FALSE(isLambdaValid(0.2999f));
    TEST_ASSERT_TRUE(isLambdaValid(0.30f));
    TEST_ASSERT_TRUE(isLambdaValid(1.0f));
    TEST_ASSERT_TRUE(isLambdaValid(5.0f));
    TEST_ASSERT_FALSE(isLambdaValid(5.01f));
}

// ---------------------------------------------------------------- UT-03
// SWR-08 / SYS-04: EGT デコード
void test_UT03_egt_decode() {
    uint8_t d[8];
    zero(d);

    d[0]           = 0xA9;  // 169 * 5 = 845
    d[1]           = 0x64;  // 100 * 5 = 500
    float egt      = 0.0f;
    DecodeResult r = decodeFrame(0x209, d, 8, kBase);
    TEST_ASSERT_TRUE(find(r, SignalId::Egt1, egt));
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 845.0f, egt);
    TEST_ASSERT_TRUE(find(r, SignalId::Egt2, egt));
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 500.0f, egt);

    d[0] = 0xFF;  // 上限 255 * 5 = 1275
    TEST_ASSERT_TRUE(find(decodeFrame(0x209, d, 8, kBase), SignalId::Egt1, egt));
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 1275.0f, egt);
}

void test_UT03_egt_validity() {
    // RSK-09: EGT 未構成時の 0 degC を「冷えている」と誤読させない
    TEST_ASSERT_FALSE(isEgtValid(0.0f));
    TEST_ASSERT_TRUE(isEgtValid(5.0f));
    TEST_ASSERT_TRUE(isEgtValid(1275.0f));
    TEST_ASSERT_FALSE(isEgtValid(1275.1f));
}

// ---------------------------------------------------------------- UT-04
// SWR-09 / SYS-05: 副信号のデコード
void test_UT04_speeds_frame() {
    uint8_t d[8];
    zero(d);
    d[0] = 0xB8;
    d[1] = 0x0B;  // RPM = 3000
    d[2] = 0x2C;
    d[3] = 0x01;  // timing = 300 * 0.02 = 6.0 deg
    d[4] = 0x14;  // injDuty = 20 * 0.5 = 10 %
    d[6] = 0x3C;  // vss = 60 km/h

    DecodeResult r = decodeFrame(0x201, d, 8, kBase);
    float v        = 0.0f;
    TEST_ASSERT_TRUE(find(r, SignalId::Rpm, v));
    TEST_ASSERT_FLOAT_WITHIN(0.5f, 3000.0f, v);
    TEST_ASSERT_TRUE(find(r, SignalId::IgnitionTiming, v));
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 6.0f, v);
    TEST_ASSERT_TRUE(find(r, SignalId::InjDuty, v));
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 10.0f, v);
    TEST_ASSERT_TRUE(find(r, SignalId::VehicleSpeed, v));
    TEST_ASSERT_FLOAT_WITHIN(0.5f, 60.0f, v);
}

void test_UT04_ignition_timing_is_signed() {
    uint8_t d[8];
    zero(d);
    // -500 * 0.02 = -10.0 deg  (0xFE0C)
    d[2]    = 0x0C;
    d[3]    = 0xFE;
    float v = 0.0f;
    TEST_ASSERT_TRUE(find(decodeFrame(0x201, d, 8, kBase), SignalId::IgnitionTiming, v));
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, -10.0f, v);
}

void test_UT04_sensors1_temperature_offset() {
    uint8_t d[8];
    zero(d);
    d[0] = 0xB8;
    d[1] = 0x0B;  // MAP = 3000 / 30 = 100.0 kPa
    d[2] = 125;   // CLT = 125 - 40 = 85 degC
    d[3] = 60;    // IAT = 60 - 40 = 20 degC
    d[7] = 120;   // FuelLevel = 120 * 0.5 = 60 %

    DecodeResult r = decodeFrame(0x203, d, 8, kBase);
    float v        = 0.0f;
    TEST_ASSERT_TRUE(find(r, SignalId::Map, v));
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 100.0f, v);
    TEST_ASSERT_TRUE(find(r, SignalId::Clt, v));
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 85.0f, v);
    TEST_ASSERT_TRUE(find(r, SignalId::Iat, v));
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 20.0f, v);
    TEST_ASSERT_TRUE(find(r, SignalId::FuelLevel, v));
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 60.0f, v);

    // 氷点下も扱えること
    zero(d);
    d[2] = 30;  // -10 degC
    TEST_ASSERT_TRUE(find(decodeFrame(0x203, d, 8, kBase), SignalId::Clt, v));
    TEST_ASSERT_FLOAT_WITHIN(0.01f, -10.0f, v);
}

void test_UT04_sensors2_battery_and_padding() {
    uint8_t d[8];
    zero(d);
    // byte0-1 はパディング。ここに値が入っていても油圧に混ざらないこと。
    d[0] = 0xFF;
    d[1] = 0xFF;
    d[2] = 0xB8;
    d[3] = 0x0B;  // OilPress = 3000 / 30 = 100.0 kPa
    d[4] = 130;   // OilTemp = 90 degC
    d[6] = 0xE8;
    d[7] = 0x35;  // BattVolt = 13800 mV = 13.8 V

    DecodeResult r = decodeFrame(0x204, d, 8, kBase);
    float v        = 0.0f;
    TEST_ASSERT_TRUE(find(r, SignalId::OilPressure, v));
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 100.0f, v);
    TEST_ASSERT_TRUE(find(r, SignalId::OilTemp, v));
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 90.0f, v);
    TEST_ASSERT_TRUE(find(r, SignalId::BattVolt, v));
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 13.8f, v);
}

void test_UT04_status_flag_bit_positions() {
    uint8_t d[8];
    zero(d);
    d[4] = status_bit::kCheckEngine | status_bit::kLambdaProtect;
    d[5] = 3;  // gear

    DecodeResult r = decodeFrame(0x200, d, 8, kBase);
    float v        = 0.0f;
    TEST_ASSERT_TRUE(find(r, SignalId::StatusFlags, v));
    const uint32_t flags = static_cast<uint32_t>(v);
    TEST_ASSERT_TRUE((flags & status_bit::kCheckEngine) != 0);
    TEST_ASSERT_TRUE((flags & status_bit::kLambdaProtect) != 0);
    TEST_ASSERT_FALSE((flags & status_bit::kRevLimit) != 0);
    TEST_ASSERT_FALSE((flags & status_bit::kFan1) != 0);

    TEST_ASSERT_TRUE(find(r, SignalId::Gear, v));
    TEST_ASSERT_FLOAT_WITHIN(0.5f, 3.0f, v);
}

// ---------------------------------------------------------------- UT-10
// SWR-06: 不正フレームの扱い
void test_UT10_short_dlc_rejected() {
    uint8_t d[8];
    zero(d);
    d[0] = 0x10;
    d[1] = 0x27;

    for (uint8_t dlc = 0; dlc < 8; ++dlc) {
        DecodeResult r = decodeFrame(0x207, d, dlc, kBase);
        TEST_ASSERT_FALSE(r.accepted);
        TEST_ASSERT_EQUAL_UINT8(0, r.count);
    }
    TEST_ASSERT_TRUE(decodeFrame(0x207, d, 8, kBase).accepted);
}

void test_UT10_null_pointer_is_safe() {
    DecodeResult r = decodeFrame(0x207, nullptr, 8, kBase);
    TEST_ASSERT_FALSE(r.accepted);
    TEST_ASSERT_EQUAL_UINT8(0, r.count);
}

void test_UT10_unused_frames_accepted_without_signals() {
    // 本機が使わないフレーム（Cams など）は「受理したが信号なし」となり、
    // 診断の unknownId カウンタを無用に増やさない
    uint8_t d[8];
    zero(d);
    DecodeResult r = decodeFrame(kBase + kOffCams, d, 8, kBase);
    TEST_ASSERT_TRUE(r.accepted);
    TEST_ASSERT_EQUAL_UINT8(0, r.count);
}

// ---------------------------------------------------------------- UT-22
// SWR-11 / SWR-29: rusEFI WBO のフレームと、0x207 の「λ 無効」の記録
void test_UT22_wbo_standard_data() {
    // Version 0xA0, Valid 1, Lambda 0x2710 (1.0), TemperatureC 0x030C (780 degC)
    const uint8_t d[8]   = {0xA0, 0x01, 0x10, 0x27, 0x0C, 0x03, 0x00, 0x00};
    const DecodeResult r = decodeWboFrame(0x190, d, 8);
    TEST_ASSERT_TRUE(r.accepted);
    float v = 0.0f;
    TEST_ASSERT_TRUE(find(r, SignalId::WboValid, v));
    TEST_ASSERT_EQUAL_FLOAT(1.0f, v);
    TEST_ASSERT_TRUE(find(r, SignalId::WboTempC, v));
    TEST_ASSERT_EQUAL_FLOAT(780.0f, v);
    TEST_ASSERT_TRUE(find(r, SignalId::WboLambda, v));  // SYS-03: 表示に使う λ
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 1.0f, v);
}

void test_UT22_wbo_invalid_lambda_not_reported() {
    // Valid = 0 のとき WBO は λ = 0 を入れてくる。λ として採用しない
    const uint8_t notValid[8] = {0xA0, 0x00, 0x00, 0x00, 0x0C, 0x02, 0x00, 0x00};
    float v                   = 0.0f;
    const DecodeResult r      = decodeWboFrame(0x190, notValid, 8);
    TEST_ASSERT_TRUE(r.accepted);
    TEST_ASSERT_FALSE(find(r, SignalId::WboLambda, v));
    TEST_ASSERT_TRUE(find(r, SignalId::WboValid, v));
    TEST_ASSERT_EQUAL_FLOAT(0.0f, v);
    // Valid = 1 でも λ が範囲外（0）なら採用しない（SYS-42）
    const uint8_t zero[8] = {0xA0, 0x01, 0x00, 0x00, 0x0C, 0x03, 0x00, 0x00};
    TEST_ASSERT_FALSE(find(decodeWboFrame(0x190, zero, 8), SignalId::WboLambda, v));
}

void test_UT22_wbo_diag_status() {
    uint8_t d[8]   = {0x10, 0x01, 0x20, 0x03, 0x40, 0x01, 0x80, 0x00};  // Status = 1 (Warmup)
    DecodeResult r = decodeWboFrame(0x191, d, 8);
    TEST_ASSERT_TRUE(r.accepted);
    float v = 0.0f;
    TEST_ASSERT_TRUE(find(r, SignalId::WboStatus, v));
    TEST_ASSERT_EQUAL_FLOAT(1.0f, v);
    d[5] = 6;  // 定義に無い状態は捨てる
    TEST_ASSERT_FALSE(decodeWboFrame(0x191, d, 8).accepted);
}

void test_UT22_wbo_rejects_bad_frames() {
    uint8_t d[8] = {0xA0, 0x01, 0x10, 0x27, 0x0C, 0x03, 0x00, 0x00};
    TEST_ASSERT_FALSE(decodeWboFrame(0x190, d, 7).accepted);    // DLC 不足
    TEST_ASSERT_FALSE(decodeWboFrame(0x192, d, 8).accepted);    // 別のインデックス
    TEST_ASSERT_TRUE(decodeWboFrame(0x192, d, 8, 1).accepted);  // インデックス 1 なら 0x192
    TEST_ASSERT_FALSE(decodeWboFrame(0x190, nullptr, 8).accepted);
    d[0] = 0xA1;  // 違う版数
    TEST_ASSERT_FALSE(decodeWboFrame(0x190, d, 8).accepted);
}

void test_UT22_fueling3_reports_lambda_validity() {
    uint8_t d[8] = {0x10, 0x27, 0, 0, 0, 0, 0, 0};  // λ = 1.0
    float v      = -1.0f;
    TEST_ASSERT_TRUE(find(decodeFrame(0x207, d, 8, kBase), SignalId::Lambda1Valid, v));
    TEST_ASSERT_EQUAL_FLOAT(1.0f, v);
    d[0] = 0;  // λ = 0: rusEFI がセンサ無効のときに送る値（DOC-13 §3.1.1）
    d[1] = 0;
    TEST_ASSERT_TRUE(find(decodeFrame(0x207, d, 8, kBase), SignalId::Lambda1Valid, v));
    TEST_ASSERT_EQUAL_FLOAT(0.0f, v);
}

// ---------------------------------------------------------------- UT-29
// SWR-107: BASE+14 UserMux（DOC-13 §3.9）
namespace {
void muxFrame(uint8_t* d, uint8_t index, int16_t a, int16_t b, int16_t c) {
    d[0] = index;
    d[1] = static_cast<uint8_t>(a & 0xFF);
    d[2] = static_cast<uint8_t>((a >> 8) & 0xFF);
    d[3] = static_cast<uint8_t>(b & 0xFF);
    d[4] = static_cast<uint8_t>((b >> 8) & 0xFF);
    d[5] = static_cast<uint8_t>(c & 0xFF);
    d[6] = static_cast<uint8_t>((c >> 8) & 0xFF);
    d[7] = kUserMuxMagic;
}
}  // namespace

void test_UT29_user_mux_values() {
    uint8_t d[8];
    float v = 0.0f;

    muxFrame(d, 0, 123, 456, 9500);  // 1.23 L / 45.6 L/h / λ 0.95
    DecodeResult r = decodeFrame(kBase + kOffUserMux, d, 8, kBase);
    TEST_ASSERT_TRUE(r.accepted);
    TEST_ASSERT_EQUAL_UINT8(3, r.count);
    TEST_ASSERT_TRUE(find(r, SignalId::FuelUsedL, v));
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 1.23f, v);
    TEST_ASSERT_TRUE(find(r, SignalId::FuelFlowLph, v));
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 45.6f, v);
    TEST_ASSERT_TRUE(find(r, SignalId::TargetLambda, v));
    TEST_ASSERT_FLOAT_WITHIN(1e-5f, 0.95f, v);

    muxFrame(d, 1, -35, 1, 52);  // STFT -3.5 % / DFCO / 吸気温補正 5.2 %
    r = decodeFrame(0x20E, d, 8, kBase);
    TEST_ASSERT_TRUE(find(r, SignalId::Stft, v));
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, -3.5f, v);
    TEST_ASSERT_TRUE(find(r, SignalId::Dfco, v));
    TEST_ASSERT_EQUAL_FLOAT(1.0f, v);
    TEST_ASSERT_TRUE(find(r, SignalId::IatFuelCorr, v));
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 5.2f, v);

    muxFrame(d, 2, 40, -3, 85);  // 水温補正 4.0 % / 大気圧補正 -0.3 % / 加速増量 0.85 ms
    r = decodeFrame(0x20E, d, 8, kBase);
    TEST_ASSERT_TRUE(find(r, SignalId::AccelEnrichMs, v));
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.85f, v);
    TEST_ASSERT_TRUE(find(r, SignalId::BaroFuelCorr, v));
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, -0.3f, v);

    muxFrame(d, 3, 853, 1234, 98);  // VE 85.3 % / 12.34 mg / 0.98 ms
    r = decodeFrame(0x20E, d, 8, kBase);
    TEST_ASSERT_TRUE(find(r, SignalId::VePct, v));
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 85.3f, v);
    TEST_ASSERT_TRUE(find(r, SignalId::BaseFuelMg, v));
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 12.34f, v);
    TEST_ASSERT_TRUE(find(r, SignalId::InjLagMs, v));
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.98f, v);

    muxFrame(d, 4, 255, -20, 15);  // 25.5 / -2.0 / 1.5 deg
    r = decodeFrame(0x20E, d, 8, kBase);
    TEST_ASSERT_TRUE(find(r, SignalId::CltIgnAdj, v));
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, -2.0f, v);
    TEST_ASSERT_TRUE(find(r, SignalId::KnockRetard, v));
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 1.5f, v);

    muxFrame(d, 5, 900, -15, kUserMuxNoValue);  // 値 C は予約
    r = decodeFrame(0x20E, d, 8, kBase);
    TEST_ASSERT_EQUAL_UINT8(2, r.count);
    TEST_ASSERT_TRUE(find(r, SignalId::IdleTargetRpm, v));
    TEST_ASSERT_EQUAL_FLOAT(900.0f, v);
    TEST_ASSERT_TRUE(find(r, SignalId::IdleIgnAdj, v));
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, -1.5f, v);

    muxFrame(d, 6, 120, 80, -12);
    r = decodeFrame(0x20E, d, 8, kBase);
    TEST_ASSERT_TRUE(find(r, SignalId::AfterStartCorr, v));
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 12.0f, v);
    TEST_ASSERT_TRUE(find(r, SignalId::IdleAirAdd, v));
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 8.0f, v);
    TEST_ASSERT_TRUE(find(r, SignalId::IatIgnAdj, v));
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, -1.2f, v);
}

void test_UT29_user_mux_no_value_and_rejects() {
    uint8_t d[8];
    float v = 0.0f;
    // 0x7FFF は「値なし」。その信号だけ出さない（作った値を入れない: RSK-01）
    muxFrame(d, 1, kUserMuxNoValue, 0, kUserMuxNoValue);
    DecodeResult r = decodeFrame(0x20E, d, 8, kBase);
    TEST_ASSERT_TRUE(r.accepted);
    TEST_ASSERT_EQUAL_UINT8(1, r.count);
    TEST_ASSERT_FALSE(find(r, SignalId::Stft, v));
    TEST_ASSERT_TRUE(find(r, SignalId::Dfco, v));
    TEST_ASSERT_EQUAL_FLOAT(0.0f, v);

    muxFrame(d, kUserMuxIndexCount, 1, 2, 3);  // 知らない番号
    TEST_ASSERT_FALSE(decodeFrame(0x20E, d, 8, kBase).accepted);
    muxFrame(d, 0, 1, 2, 3);
    d[7] = kUserExtraMagic;  // 識別子違い
    TEST_ASSERT_FALSE(decodeFrame(0x20E, d, 8, kBase).accepted);
    d[7] = kUserMuxMagic;
    TEST_ASSERT_FALSE(decodeFrame(0x20E, d, 7, kBase).accepted);  // DLC 不足
    TEST_ASSERT_FALSE(decodeFrame(0x20F, d, 8, kBase).accepted);  // 範囲の 1 つ上
}

// SWR-108: WBO DiagData の内部抵抗とヒータ出力
void test_UT29_wbo_diag_esr_and_heater() {
    uint8_t d[8] = {0x2C, 0x01, 0x20, 0x03, 0x40, 0x02, 0xFF, 0x00};  // Esr 300 / Status 2 / Heater 255
    const DecodeResult r = decodeWboFrame(0x191, d, 8);
    float v              = 0.0f;
    TEST_ASSERT_TRUE(find(r, SignalId::WboEsr, v));
    TEST_ASSERT_EQUAL_FLOAT(300.0f, v);
    TEST_ASSERT_TRUE(find(r, SignalId::WboHeaterPct, v));
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 100.0f, v);
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_UT29_user_mux_values);
    RUN_TEST(test_UT29_user_mux_no_value_and_rejects);
    RUN_TEST(test_UT29_wbo_diag_esr_and_heater);
    RUN_TEST(test_UT01_base_id_offset);
    RUN_TEST(test_UT01_out_of_range_id_rejected);
    RUN_TEST(test_UT01_extended_id_uses_same_arithmetic);
    RUN_TEST(test_user_extra_frame);
    RUN_TEST(test_fueling_injector_pulse);
    RUN_TEST(test_user_extra2_injection_timing);
    RUN_TEST(test_UT02_lambda_decode);
    RUN_TEST(test_UT02_lambda_is_little_endian);
    RUN_TEST(test_UT02_lambda_validity);
    RUN_TEST(test_UT03_egt_decode);
    RUN_TEST(test_UT03_egt_validity);
    RUN_TEST(test_UT04_speeds_frame);
    RUN_TEST(test_UT04_ignition_timing_is_signed);
    RUN_TEST(test_UT04_sensors1_temperature_offset);
    RUN_TEST(test_UT04_sensors2_battery_and_padding);
    RUN_TEST(test_UT04_status_flag_bit_positions);
    RUN_TEST(test_UT10_short_dlc_rejected);
    RUN_TEST(test_UT10_null_pointer_is_safe);
    RUN_TEST(test_UT10_unused_frames_accepted_without_signals);
    RUN_TEST(test_UT22_wbo_standard_data);
    RUN_TEST(test_UT22_wbo_diag_status);
    RUN_TEST(test_UT22_wbo_invalid_lambda_not_reported);
    RUN_TEST(test_UT22_wbo_rejects_bad_frames);
    RUN_TEST(test_UT22_fueling3_reports_lambda_validity);
    return UNITY_END();
}
