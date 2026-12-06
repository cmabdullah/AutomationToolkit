#include "device_state.h"

#include <cmath>
#include <cstring>
#include <IRutils.h>

namespace {
const uint8_t kInitialState[kDaikin216StateLength] = {
  0x02, 0x20, 0xE0, 0x04, 0x00, 0x00, 0x00, 0x06,
  0x02, 0x20, 0xE0, 0x04, 0x00, 0x31, 0x20, 0x80,
  0xAF, 0x00, 0x00, 0x06, 0x60, 0x00, 0x00, 0x80,
  0x00, 0x06, 0x72
};

enum Field { POWER, TEMPERATURE, DELTA, MODE, FAN, POSITION, LED, FIELD_COUNT };
const char* const kFields[] = {"power", "temperature", "delta", "mode", "fan", "position", "led"};

bool isText(const cJSON* value, const char* expected) {
  return cJSON_IsString(value) && std::strcmp(value->valuestring, expected) == 0;
}

bool isInteger(const cJSON* value) {
  return cJSON_IsNumber(value) && std::isfinite(value->valuedouble) &&
      std::floor(value->valuedouble) == value->valuedouble;
}

void rememberManual(DeviceState& state, const IRDaikin216& ac) {
  if (ac.getMode() == kDaikinAuto) return;
  const uint8_t temp = ac.getTemp();
  if (temp >= kMinTemperature && temp <= kMaxTemperature) state.manualTemperature = temp;
  const uint8_t fan = ac.getFan();
  if ((fan >= 1 && fan <= 5) || fan == kDaikinFanAuto || fan == kDaikinFanQuiet)
    state.manualFan = fan;
}

const char* modeName(uint8_t mode) {
  switch (mode) {
    case kDaikinAuto: return "auto";
    case kDaikinCool: return "cool";
    case kDaikinHeat: return "heat";
    case kDaikinDry: return "dry";
    case kDaikinFan: return "fan";
    default: return "unknown";
  }
}

const char* fanName(uint8_t fan) {
  switch (fan) {
    case 1: return "low";
    case 3: return "medium";
    case 5: return "high";
    case kDaikinFanAuto: return "auto";
    case kDaikinFanQuiet: return "quiet";
    default: return "unknown";
  }
}
}  // namespace

void initializeDeviceState(DeviceState& state) {
  state = DeviceState{};
  std::memcpy(state.raw, kInitialState, sizeof(state.raw));
}

PatchResult stageDevicePatch(const DeviceState& current, const cJSON* patch,
                             DeviceState& next) {
  if (!cJSON_IsObject(patch) || cJSON_GetArraySize(patch) == 0)
    return {400, "expected a nonempty JSON object", false};

  const cJSON* fields[FIELD_COUNT] = {};
  for (const cJSON* item = patch->child; item; item = item->next) {
    int field = 0;
    while (field < FIELD_COUNT && std::strcmp(item->string, kFields[field]) != 0) ++field;
    if (field == FIELD_COUNT) return {400, "unknown or read-only property", false};
    if (fields[field]) return {400, "duplicate property", false};
    fields[field] = item;
  }
  if (fields[TEMPERATURE] && fields[DELTA])
    return {400, "temperature and delta cannot be combined", false};
  if (fields[POWER] && !isText(fields[POWER], "on") && !isText(fields[POWER], "off"))
    return {400, "power must be on or off", false};
  if (fields[LED] && !cJSON_IsBool(fields[LED]))
    return {400, "led must be a boolean", false};
  if (fields[TEMPERATURE] && !isInteger(fields[TEMPERATURE]))
    return {400, "temperature must be an integer", false};
  if (fields[DELTA] && (!isInteger(fields[DELTA]) ||
      (fields[DELTA]->valuedouble != 1 && fields[DELTA]->valuedouble != -1)))
    return {400, "delta must be 1 or -1", false};

  IRDaikin216 ac(0);  // State conversion only; never begin() or send() on this object.
  ac.setRaw(current.raw);
  uint8_t targetMode = ac.getMode();
  if (fields[MODE]) {
    if (isText(fields[MODE], "cool")) targetMode = kDaikinCool;
    else if (isText(fields[MODE], "heat")) targetMode = kDaikinHeat;
    else if (isText(fields[MODE], "auto")) targetMode = kDaikinAuto;
    else return {400, "mode must be cool, heat, or auto", false};
  }

  uint8_t targetFan = 0;
  if (fields[FAN]) {
    const uint8_t speeds[] = {1, 3, 5, kDaikinFanAuto};
    for (uint8_t speed : speeds) {
      if (isText(fields[FAN], fanName(speed)) ||
          (cJSON_IsNumber(fields[FAN]) && fields[FAN]->valuedouble == speed)) targetFan = speed;
    }
    if (!targetFan) return {400, "fan must be low, medium, high, auto, or numeric 1, 3, 5, 10", false};
  }
  uint8_t direction = 0;
  if (fields[POSITION]) {
    if (isText(fields[POSITION], "auto")) direction = 0xF;
    else if (isInteger(fields[POSITION]) && fields[POSITION]->valuedouble >= 1 &&
             fields[POSITION]->valuedouble <= 5)
      direction = static_cast<uint8_t>(fields[POSITION]->valuedouble);
    else return {400, "position must be an integer from 1 to 5 or auto", false};
  }

  // Constraints use the FINAL mode, independently of JSON property order.
  if (targetMode == kDaikinAuto) {
    if (fields[TEMPERATURE] || fields[DELTA])
      return {409, "select cool or heat before setting temperature", false};
    if (fields[FAN] && targetFan != kDaikinFanAuto)
      return {409, "auto mode requires auto fan", false};
  }

  next = current;
  const bool acUpdate = fields[POWER] || fields[TEMPERATURE] || fields[DELTA] ||
      fields[MODE] || fields[FAN] || fields[POSITION];
  if (acUpdate) rememberManual(next, ac);
  if (fields[MODE]) {
    ac.setMode(targetMode);
    ac.setFan(targetMode == kDaikinAuto ? kDaikinFanAuto : next.manualFan);
    uint8_t raw[kDaikin216StateLength];
    std::memcpy(raw, ac.getRaw(), sizeof(raw));
    // Set the WHOLE byte: leaving E0 must also clear its otherwise unused high bit.
    raw[14] = targetMode == kDaikinAuto ? 0xE0 : (next.manualTemperature << 1);
    ac.setRaw(raw);
  }
  if (fields[TEMPERATURE] || fields[DELTA]) {
    const double target = fields[TEMPERATURE] ? fields[TEMPERATURE]->valuedouble :
        ac.getTemp() + fields[DELTA]->valuedouble;
    if (target < kMinTemperature || target > kMaxTemperature)
      return {422, "target temperature must be between 16 and 30 C", false};
    ac.setTemp(static_cast<uint8_t>(target));
  }
  if (fields[FAN]) ac.setFan(targetFan);
  if (fields[POWER]) ac.setPower(isText(fields[POWER], "on"));
  if (fields[POSITION]) {
    uint8_t raw[kDaikin216StateLength];
    std::memcpy(raw, ac.getRaw(), sizeof(raw));
    raw[16] = (raw[16] & 0xF0) | direction;
    ac.setRaw(raw);
  }
  if (fields[LED]) next.led = cJSON_IsTrue(fields[LED]);
  if (acUpdate) {
    rememberManual(next, ac);
    std::memcpy(next.raw, ac.getRaw(), sizeof(next.raw));  // Recalculate both checksums.
  }
  return {200, nullptr, acUpdate};
}

void recordReceivedIr(DeviceState& state, ReceivedIr& last,
                      const decode_results& capture) {
  // Library formatting accepts a non-const pointer but does not need to alter the caller's capture.
  decode_results copy = capture;
  last.received = true;
  last.protocol = capture.decode_type;
  last.code = resultToHexidecimal(&copy).c_str();
  last.bits = capture.bits;
  last.overflow = capture.overflow;
  last.stateApplied = capture.decode_type == DAIKIN216 && capture.bits == kDaikin216Bits &&
      !capture.overflow && IRDaikin216::validChecksum(copy.state, kDaikin216StateLength);
  if (last.stateApplied) {
    IRDaikin216 ac(0);
    ac.setRaw(state.raw);
    rememberManual(state, ac);
    ac.setRaw(capture.state);
    rememberManual(state, ac);
    std::memcpy(state.raw, capture.state, sizeof(state.raw));
  }
}

char* serializeDeviceState(const DeviceState& state, const ReceivedIr& last, bool sent) {
  IRDaikin216 ac(0);
  ac.setRaw(state.raw);
  decode_results message = {};
  message.decode_type = DAIKIN216;
  message.bits = kDaikin216Bits;
  std::memcpy(message.state, state.raw, sizeof(state.raw));
  const uint8_t direction = state.raw[16] & 0xF;
  cJSON* json = cJSON_CreateObject();
  if (!json) return nullptr;
  bool ok = cJSON_AddBoolToObject(json, "sent", sent) &&
      cJSON_AddStringToObject(json, "protocol", "DAIKIN216") &&
      cJSON_AddStringToObject(json, "power", ac.getPower() ? "on" : "off") &&
      (ac.getMode() == kDaikinAuto ? cJSON_AddNullToObject(json, "temperature") :
       cJSON_AddNumberToObject(json, "temperature", ac.getTemp())) &&
      cJSON_AddStringToObject(json, "mode", modeName(ac.getMode())) &&
      cJSON_AddNumberToObject(json, "modeCode", ac.getMode()) &&
      cJSON_AddStringToObject(json, "fan", fanName(ac.getFan())) &&
      cJSON_AddNumberToObject(json, "fanSpeed", ac.getFan()) &&
      cJSON_AddNumberToObject(json, "swingCode", direction) &&
      cJSON_AddBoolToObject(json, "swingHorizontal", ac.getSwingHorizontal()) &&
      cJSON_AddBoolToObject(json, "quiet", ac.getQuiet()) &&
      cJSON_AddBoolToObject(json, "powerful", ac.getPowerful()) &&
      cJSON_AddBoolToObject(json, "led", state.led) &&
      cJSON_AddStringToObject(json, "code", resultToHexidecimal(&message).c_str()) &&
      cJSON_AddNumberToObject(json, "bits", kDaikin216Bits);
  if (direction == 15) ok = ok && cJSON_AddStringToObject(json, "position", "auto");
  else if (direction >= 1 && direction <= 5)
    ok = ok && cJSON_AddNumberToObject(json, "position", direction);
  else ok = ok && cJSON_AddNullToObject(json, "position");
  cJSON* received = cJSON_AddObjectToObject(json, "lastReceived");
  ok = ok && received &&
      cJSON_AddBoolToObject(received, "received", last.received) &&
      cJSON_AddStringToObject(received, "protocol", typeToString(last.protocol).c_str()) &&
      cJSON_AddStringToObject(received, "code", last.code.c_str()) &&
      cJSON_AddNumberToObject(received, "bits", last.bits) &&
      cJSON_AddBoolToObject(received, "overflow", last.overflow) &&
      cJSON_AddBoolToObject(received, "stateApplied", last.stateApplied);
  char* output = ok ? cJSON_PrintUnformatted(json) : nullptr;
  cJSON_Delete(json);
  return output;
}
