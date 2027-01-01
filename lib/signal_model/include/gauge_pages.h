// M5Dial のページの定義（SYS-65 / SWR-109 / DOC-23 §8.3）
//
// HW 非依存（DEC-06）。どの信号をどのページに、どの名前・単位・書式で出すかだけを決める。
// 描画は src/main.cpp（M5GFX）が、どのページを出すかは auto_pager.h が決める。
//
// 文字は ASCII のみ（M5GFX の書体に合わせる）。
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdio>

#include "lambda_sensor_state.h"
#include "signal_store.h"

namespace cm {

constexpr size_t kGaugeMaxItems = 4;  ///< 1 ページに並べる項目の上限（240 px の円に読める大きさで入る数）

/// 値の書き方
enum class GaugeFormat : uint8_t {
    Number,     ///< 数値（decimals 桁）
    OnOff,      ///< 0 以外なら "ON"（文字の値）
    FlagBit,    ///< StatusFlags の mask のビットが立っていれば "ON"（文字の値）
    WboStatus,  ///< WBO の状態を文字で（文字の値）
    Lambda,     ///< AFR 表示なら AFR（1 桁）、λ 表示なら λ（3 桁）。単位も合わせる
    SinceStart, ///< 始動からの秒数（本機が求める。GaugeContext から取る。id は使わない）
};

struct GaugeItem {
    SignalId id;
    const char* label;  ///< 項目名（値の上に小さく出す）
    const char* unit;   ///< 単位（値の下に小さく出す。Lambda では使わない）
    uint8_t decimals;   ///< 小数の桁数（Number のとき）
    GaugeFormat format = GaugeFormat::Number;
    uint32_t mask      = 0;  ///< FlagBit のビット
};

/// ページの識別子。並びは表示の順ではない（巡回の順は auto_pager.h の rotation）
enum class PageId : uint8_t {
    FuelUse = 0,
    ClosedLoop,
    Corr,
    FuelCalc,
    IgnCalc,
    IdleCtrl,
    Heat,    ///< 自動表示で出る。一度出たら巡回に加わる
    Wbo,
    Lambda,  ///< 元からある λ のページ（数値ページではない）
    Start,   ///< 自動表示でだけ出る
    Count
};

constexpr size_t kPageCount = static_cast<size_t>(PageId::Count);

struct GaugePage {
    const char* title;
    uint8_t count;  ///< 0 なら数値ページではない（λ のページ）
    GaugeItem items[kGaugeMaxItems];
};

// PageId の並びと同じ順に書く（static_assert で数を確かめる）
inline constexpr GaugePage kGaugePages[] = {
    {"FUEL USE",
     4,
     {{SignalId::FuelUsedL, "USED", "L", 2},
      {SignalId::FuelFlowLph, "FLOW", "L/h", 1},
      {SignalId::FuelEcoInstant, "INST", "km/L", 1},
      {SignalId::FuelEcoAvg, "AVG", "km/L", 1}}},
    {"CLOSED LOOP",
     4,
     {{SignalId::TargetLambda, "TGT", "", 0, GaugeFormat::Lambda},
      {SignalId::WboLambda, "ACT", "", 0, GaugeFormat::Lambda},
      {SignalId::Stft, "STFT", "%", 1},
      {SignalId::Dfco, "DFCO", "", 0, GaugeFormat::OnOff}}},
    {"CORR",
     4,
     {{SignalId::IatFuelCorr, "IAT", "%", 1},
      {SignalId::CltFuelCorr, "CLT", "%", 1},
      {SignalId::BaroFuelCorr, "BARO", "%", 1},
      {SignalId::AccelEnrichMs, "AE", "ms", 2}}},
    {"FUEL CALC",
     4,
     {{SignalId::VePct, "VE", "%", 1},
      {SignalId::BaseFuelMg, "BASE", "mg", 2},
      {SignalId::InjLagMs, "LAG", "ms", 2},
      {SignalId::InjPulseMs, "PW", "ms", 2}}},
    {"IGN CALC",
     4,
     {{SignalId::BaseIgnAdv, "BASE", "deg", 1},
      {SignalId::CltIgnAdj, "CLT", "deg", 1},
      {SignalId::IatIgnAdj, "IAT", "deg", 1},
      {SignalId::IgnitionTiming, "ADV", "deg", 1}}},
    {"IDLE CTRL",
     4,
     {{SignalId::IdleTargetRpm, "TGT", "rpm", 0},
      {SignalId::Rpm, "RPM", "rpm", 0},
      {SignalId::IdlePosition, "ISCV", "%", 1},
      {SignalId::IdleIgnAdj, "IDLE", "deg", 1}}},
    {"HEAT",
     4,
     {{SignalId::Iat, "IAT", "C", 0},
      {SignalId::StatusFlags, "FAN", "", 0, GaugeFormat::FlagBit, status_bit::kFan1},
      {SignalId::BattVolt, "BATT", "V", 1},
      {SignalId::IatIgnAdj, "IAT ADJ", "deg", 1}}},
    {"WBO",
     4,
     {{SignalId::WboStatus, "STATUS", "", 0, GaugeFormat::WboStatus},
      {SignalId::WboTempC, "TEMP", "C", 0},
      {SignalId::WboEsr, "ESR", "ohm", 0},
      {SignalId::WboHeaterPct, "HEATER", "%", 0}}},
    {"", 0, {}},  // Lambda
    {"START",
     4,
     {{SignalId::Rpm, "SINCE", "s", 0, GaugeFormat::SinceStart},
      {SignalId::AfterStartCorr, "ASE", "%", 1},
      {SignalId::CltFuelCorr, "CLT", "%", 1},
      {SignalId::IdlePosition, "ISCV", "%", 1}}},
};
static_assert(sizeof(kGaugePages) / sizeof(kGaugePages[0]) == kPageCount, "kGaugePages は PageId の数と同じ");

constexpr const GaugePage& gaugePage(PageId id) {
    return kGaugePages[static_cast<size_t>(id)];
}

/// 書式に必要な表示設定
struct GaugeContext {
    bool showAfr = true;
    float stoich = 14.7f;
    bool running = false;       ///< エンジン回転中（SINCE を出せる）
    uint32_t sinceStartS = 0;   ///< 始動からの秒数
};

/// 書いた値の種類
struct GaugeValue {
    bool has    = false;  ///< 値がある（Lost なら false で buf は "--"）
    bool isText = false;  ///< 文字の値（DSEG7 では書けないのでラベルの書体で描く）
};

/// WBO の状態の表示名（rusefi::WboStatus の値の順）
inline const char* wboStatusText(int status) {
    static const char* const kNames[] = {"PRE", "WARM", "OK", "NOHEAT", "HOT", "COLD"};
    return (status >= 0 && status < 6) ? kNames[status] : "?";
}

/// 項目の値を文字列にする。
/// 信号が Lost のときは "--" を書き has = false（古い値を出さない。RSK-01）。
inline GaugeValue formatGaugeValue(char* buf, size_t size, const Snapshot& snap, const GaugeItem& item,
                                   const GaugeContext& ctx) {
    GaugeValue r;
    if (item.format == GaugeFormat::SinceStart) {
        // 回転中だけ出す。止まっていれば "--"（古い値を出さない）
        r.has = ctx.running;
        if (r.has) {
            snprintf(buf, size, "%lu", static_cast<unsigned long>(ctx.sinceStartS));
        } else {
            snprintf(buf, size, "--");
        }
        return r;
    }
    float v = 0.0f;
    const bool has = (item.format == GaugeFormat::WboStatus) ? effectiveWboStatus(snap, v) : snap.get(item.id, v);
    if (!has) {
        snprintf(buf, size, "--");
        return r;
    }
    r.has = true;
    switch (item.format) {
        case GaugeFormat::OnOff:
            r.isText = true;
            snprintf(buf, size, "%s", (v != 0.0f) ? "ON" : "OFF");
            break;
        case GaugeFormat::FlagBit:
            r.isText = true;
            snprintf(buf, size, "%s", (static_cast<uint32_t>(v) & item.mask) ? "ON" : "OFF");
            break;
        case GaugeFormat::WboStatus:
            r.isText = true;
            snprintf(buf, size, "%s", wboStatusText(static_cast<int>(v + 0.5f)));
            break;
        case GaugeFormat::Lambda:
            if (ctx.showAfr) {
                snprintf(buf, size, "%.1f", static_cast<double>(v * ctx.stoich));
            } else {
                snprintf(buf, size, "%.3f", static_cast<double>(v));
            }
            break;
        case GaugeFormat::Number:
        default:
            snprintf(buf, size, "%.*f", static_cast<int>(item.decimals), static_cast<double>(v));
            break;
    }
    return r;
}

/// 項目の単位（Lambda は表示設定で変わる）
inline const char* gaugeUnit(const GaugeItem& item, const GaugeContext& ctx) {
    if (item.format == GaugeFormat::Lambda) {
        return ctx.showAfr ? "AFR" : "LAMBDA";
    }
    return item.unit;
}

/// ページ番号を delta だけ進め、0..count-1 に巻き戻す（delta は負でもよい）。
constexpr int wrapPage(int page, int delta, int count) {
    return (count <= 0) ? 0 : (((page + delta) % count) + count) % count;
}

}  // namespace cm
