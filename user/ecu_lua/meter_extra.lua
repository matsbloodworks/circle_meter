-- Fuel economy gauge + extra data for the add-on meters
-- (2.1" LCD meter and M5Dial; one script serves both on the same CAN bus).
-- Paste into rusEFI Console > Lua Scripting.
-- Comments are ASCII only: the Console showed Japanese comments as "????".
--
-- The first half is the original fuel economy script (Lua gauges 1-3 unchanged).
-- The second half sends values the ECU does not broadcast by itself.
-- A meter ignores frames it does not know, so sending all of them is safe
-- even when only one of the meters is fitted.
--
-- Frame 1: ID = verboseCanBaseAddress + 12 (0x20C by default)
--   byte0-1 : instant fuel economy, 0.1 km/L per bit, low byte first
--   byte2-3 : average fuel economy, 0.1 km/L per bit, low byte first
--   byte4   : ISCV duty, 0.5 % per bit
--   byte5   : barometric pressure, 0.5 kPa per bit
--   byte6   : ignition dwell, 0.05 ms per bit
--   byte7   : marker 0xC1 (the meter ignores frames without it)
-- Frame 2: ID = verboseCanBaseAddress + 13 (0x20D by default)
--   byte0-1 : injection timing, 0.1 deg per bit, signed, low byte first
--   byte2   : knock count, low 8 bits (the meter shows KNOCK when it changes)
--   byte3   : knock retard, 0.1 deg per bit
--   byte4   : bit0 = byte2 valid, bit1 = byte3 valid, bit2 = byte5 valid
--   byte5   : oil temperature, 1 deg C per bit, value + 40
--   byte7   : marker 0xC2
-- Frame 3: ID = verboseCanBaseAddress + 14 (0x20E by default), see below.
-- Must match lib/rusefi_can/include/rusefi_can_spec.h on the meter side.

-- User settings
local injectorFlowCc = 295
local numCylinders = 4
local updateRateHz = 10
local canBus = 1          -- CAN bus the meter is on (1 or 2)
local canId = 0x200 + 12  -- change 0x200 if verboseCanBaseAddress is not the default
-- Oil temperature sensors that output a voltage (Toyota 89448-33010) are read as an
-- Aux Linear sensor, which the ECU does not broadcast. Set nil if not used.
local oilTempSensorName = "AuxLinear1"
local sendDialPages = true  -- false: skip frame 3 (only needed by the M5Dial pages)

-- Internal state
local totalFuelUsedL = 0
local totalDistanceKm = 0
setTickRate(updateRateHz)

-- Convert a value to an integer 0..maxRaw (clamped)
local function toRaw(value, scale, maxRaw)
    local raw = math.floor(value / scale + 0.5)
    if raw < 0 then raw = 0 end
    if raw > maxRaw then raw = maxRaw end
    return raw
end

-- ---------------------------------------------------------------------------
-- Frame 3: ID = verboseCanBaseAddress + 14 (0x20E by default), multiplexed.
-- ECU calculation results for the M5Dial pages (docs/13_ICD_rusefi_can.md 3.9).
--   byte0   : index 0..6
--   byte1-2 : value A, int16, low byte first
--   byte3-4 : value B
--   byte5-6 : value C
--   byte7   : marker 0xC3
-- 0x7FFF means "no value": the meter shows "--" for it.
--
-- Output names differ between rusEFI versions, so each value lists candidate
-- names. The first one that returns a number is used and printed once to the
-- Lua console ("meter: STFT <- name"). A value with no working name is given
-- up after about 5 s and sent as "no value". Add the right name to the list
-- if one of your values stays "--" on the meter.
--
-- kind "ratio": the ECU gives a factor (1.05); the meter wants +5.0 %.
-- PCT100_NAMES: names that give 100 x factor (105 = +5 %). Gego is the bank 1
-- STFT that Lua can read (array fields such as stftCorrection[0] are not
-- reachable through getOutput).
local NO_VALUE = 0x7FFF
local PCT100_NAMES = {Gego = true}
local GIVE_UP_TICKS = 50

local muxSlots = {
    -- index 0: fuel used / flow are computed above; target lambda from the ECU
    {name = "TGT LAMBDA", scale = 0.0001, cand = {"targetLambda", "fuel_targetLambda"}},
    -- index 1
    {name = "STFT", scale = 0.1, cand = {"Gego", "fuelPidCorrection0", "fuelPidCorrection1", "stftCorrection"}},
    {name = "DFCO", scale = 1, cand = {"dfcoActive", "isDfcoActive", "m_isDfcoActive"}},
    {name = "IAT CORR", scale = 0.1, kind = "ratio",
     cand = {"running.intakeTemperatureCoefficient", "intakeTemperatureCoefficient", "iatCorrection"}},
    -- index 2
    {name = "CLT CORR", scale = 0.1, kind = "ratio",
     cand = {"running.coolantTemperatureCoefficient", "coolantTemperatureCoefficient", "cltCorrection"}},
    {name = "BARO CORR", scale = 0.1, kind = "ratio", cand = {"baroCorrection"}},
    {name = "AE", scale = 0.01, cand = {"tpsAccelFuel", "tpsAccelEnrich", "accelEnrichment"}},
    -- index 3
    {name = "VE", scale = 0.1, cand = {"currentVe", "veValue", "VE"}},
    {name = "BASE FUEL", scale = 0.01, cand = {"running.baseFuel", "baseFuel"}},
    {name = "LAG", scale = 0.01, cand = {"injectorLag", "m_deadtime"}},
    -- index 4
    {name = "BASE ADV", scale = 0.1, cand = {"baseIgnitionAdvance"}},
    {name = "CLT ADJ", scale = 0.1, cand = {"cltTimingCorrection"}},
    {name = "KNOCK RET", scale = 0.1, cand = {"m_knockRetard", "knockRetard"}},
    -- index 5 (value C is reserved)
    {name = "IDLE TGT", scale = 1, cand = {"idleTargetRpm", "targetIdleRpm", "targetRpmByClt"}},
    {name = "IDLE ADV", scale = 0.1, cand = {"timingPidCorrection", "idleTimingCorrection"}},
    -- index 6
    {name = "ASE", scale = 0.1, kind = "ratio",
     cand = {"running.postCrankingFuelCorrection", "postCrankingFuelCorrection"}},
    {name = "IDLE AIR+", scale = 0.1, cand = {"iacByTpsTaper", "idleCrankingTaper"}},
    {name = "IAT ADJ", scale = 0.1, cand = {"timingIatCorrection"}},
}

-- Console messages wait here and are printed one per tick: the ECU drops
-- lines when many are printed at once.
local msgQueue = {}
local msgHead = 1
local msgTail = 0
local function queueMsg(text)
    msgTail = msgTail + 1
    msgQueue[msgTail] = text
end

-- No real output is anywhere near this big. An unknown name returns a huge
-- error code instead of nil, so such a value means "not this name".
local MAX_PLAUSIBLE = 1000000

-- Read one candidate. pcall: some versions raise an error for unknown names.
-- The rusEFI Lua lacks parts of the base library (no ipairs), so pcall and
-- type are only used when present.
local function tryOutput(name)
    local ok, v = true, nil
    if pcall ~= nil then
        ok, v = pcall(getOutput, name)
    else
        v = getOutput(name)
    end
    if not ok or v == nil then return nil end
    if type ~= nil and type(v) ~= "number" then return nil end
    if v ~= v or v > MAX_PLAUSIBLE or v < -MAX_PLAUSIBLE then return nil end  -- v ~= v: NaN
    return v
end

-- Value of a slot, or nil. Remembers the name that worked.
local function readSlot(slot)
    if slot.found then
        return tryOutput(slot.found)
    end
    if slot.gaveUp then return nil end
    -- numeric loop: the rusEFI Lua has no ipairs
    for k = 1, #slot.cand do
        local name = slot.cand[k]
        local v = tryOutput(name)
        if v ~= nil then
            slot.found = name
            queueMsg("meter: " .. slot.name .. " <- " .. name)
            return v
        end
    end
    slot.tries = (slot.tries or 0) + 1
    if slot.tries >= GIVE_UP_TICKS then
        slot.gaveUp = true
        queueMsg("meter: " .. slot.name .. " not found (shown as --)")
    end
    return nil
end

local function slotValue(i)
    local slot = muxSlots[i]
    local v = readSlot(slot)
    if v == nil then return nil, slot.scale end
    if slot.kind == "ratio" then v = (v - 1) * 100 end
    if PCT100_NAMES[slot.found] then v = v - 100 end
    return v, slot.scale
end

-- Knock values for frame 2 (same name search as the slots above)
local knockCountSlot = {name = "KNOCK CNT", scale = 1, cand = {"knockCount", "m_knockCount"}}
local knockRetardSlot = {name = "KNOCK RET", scale = 0.1, cand = {"m_knockRetard", "knockRetard"}}
local function readKnock(slot)
    local v = readSlot(slot)
    return v
end

-- int16 as two bytes; nil -> NO_VALUE
local function s16(value, scale)
    local raw = NO_VALUE
    if value ~= nil then
        raw = math.floor(value / scale + 0.5)
        if raw < -32768 then raw = -32768 end
        if raw > 32766 then raw = 32766 end  -- 32767 is reserved for "no value"
    end
    if raw < 0 then raw = raw + 65536 end
    return raw % 256, math.floor(raw / 256)
end

local function sendMuxFrame(index, a, sa, b, sb, c, sc)
    local a0, a1 = s16(a, sa)
    local b0, b1 = s16(b, sb)
    local c0, c1 = s16(c, sc)
    txCan(canBus, canId + 2, 0, {index, a0, a1, b0, b1, c0, c1, 0xC3})
end

function sendMux(fuelFlowLh)
    local function v(i) return slotValue(i) end
    local tl, tls = v(1)
    sendMuxFrame(0, totalFuelUsedL, 0.01, fuelFlowLh, 0.1, tl, tls)
    local a, sa = v(2); local b, sb = v(3); local c, sc = v(4)
    sendMuxFrame(1, a, sa, b, sb, c, sc)
    a, sa = v(5); b, sb = v(6); c, sc = v(7)
    sendMuxFrame(2, a, sa, b, sb, c, sc)
    a, sa = v(8); b, sb = v(9); c, sc = v(10)
    sendMuxFrame(3, a, sa, b, sb, c, sc)
    a, sa = v(11); b, sb = v(12); c, sc = v(13)
    sendMuxFrame(4, a, sa, b, sb, c, sc)
    a, sa = v(14); b, sb = v(15)
    sendMuxFrame(5, a, sa, b, sb, nil, 1)
    a, sa = v(16); b, sb = v(17); c, sc = v(18)
    sendMuxFrame(6, a, sa, b, sb, c, sc)
end

function onTick()
    local vss = getSensor("VehicleSpeed") or 0
    local rpm = getSensor("Rpm") or 0
    local duty = getOutput("injectorDutyCycle") or 0
    local fuelFlowLh = (injectorFlowCc * numCylinders * (duty / 100) * 60) / 1000
    local instantKml = 0
    if vss > 2 then
        if fuelFlowLh > 0 then
            instantKml = vss / fuelFlowLh
        else
            instantKml = 99.9
        end
    end
    local dt = 1 / updateRateHz
    local fuelStepL = (fuelFlowLh / 3600) * dt
    local distanceStepKm = (vss / 3600) * dt
    if rpm > 100 then
        totalFuelUsedL = totalFuelUsedL + fuelStepL
        totalDistanceKm = totalDistanceKm + distanceStepKm
    end
    local averageKml = 0
    if totalFuelUsedL > 0.001 then
        averageKml = totalDistanceKm / totalFuelUsedL
    end
    setLuaGauge(1, instantKml)
    setLuaGauge(2, averageKml)
    setLuaGauge(3, totalFuelUsedL)

    -- Added below: send to the meter
    local idlePct = getOutput("currentIdlePosition") or 0
    local baroKpa = getSensor("BarometricPressure") or 0
    local dwellMs = getOutput("sparkDwell") or 0
    local injTimingDeg = getOutput("injectionOffset") or 0
    local knockCount = readKnock(knockCountSlot)
    local knockRetard = readKnock(knockRetardSlot)

    -- Fuel economy is capped at 99.9 km/L (same as the fuel-cut display)
    local instRaw = toRaw(math.min(instantKml, 99.9), 0.1, 999)
    local avgRaw = toRaw(math.min(averageKml, 99.9), 0.1, 999)

    txCan(canBus, canId, 0, {
        instRaw % 256, math.floor(instRaw / 256),
        avgRaw % 256, math.floor(avgRaw / 256),
        toRaw(idlePct, 0.5, 200),
        toRaw(baroKpa, 0.5, 255),
        toRaw(dwellMs, 0.05, 255),
        0xC1
    })

    -- Negative timing is sent as value + 65536 (two's complement)
    local timRaw = math.floor(injTimingDeg * 10 + 0.5)
    if timRaw < -32768 then timRaw = -32768 end
    if timRaw > 32767 then timRaw = 32767 end
    if timRaw < 0 then timRaw = timRaw + 65536 end
    local extraFlags = 0
    local knockCountRaw = 0
    local knockRetardRaw = 0
    if knockCount ~= nil then
        extraFlags = extraFlags + 1
        knockCountRaw = math.floor(knockCount) % 256
    end
    if knockRetard ~= nil then
        extraFlags = extraFlags + 2
        knockRetardRaw = toRaw(knockRetard, 0.1, 255)
    end
    -- getSensor returns nil while the sensor is not valid: the meter then shows "--"
    local oilTempRaw = 0
    local oilTempC = nil
    if oilTempSensorName ~= nil then oilTempC = getSensor(oilTempSensorName) end
    if oilTempC ~= nil then
        extraFlags = extraFlags + 4
        oilTempRaw = toRaw(oilTempC + 40, 1, 255)
    end
    txCan(canBus, canId + 1, 0, {
        timRaw % 256, math.floor(timRaw / 256),
        knockCountRaw, knockRetardRaw, extraFlags, oilTempRaw, 0, 0xC2
    })

    if sendDialPages then
        sendMux(fuelFlowLh)
    end

    if msgQueue[msgHead] ~= nil then
        print(msgQueue[msgHead])
        msgQueue[msgHead] = nil
        msgHead = msgHead + 1
    end
end
