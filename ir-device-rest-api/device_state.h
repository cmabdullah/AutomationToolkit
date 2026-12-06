#pragma once

#include <cstdint>
#include <string>
#include <IRremoteESP8266.h>
#include <IRrecv.h>
#include <ir_Daikin.h>
#include <cJSON.h>

constexpr uint8_t kMinTemperature = 16;
constexpr uint8_t kMaxTemperature = 30;
constexpr size_t kMaxPatchBytes = 128;

struct DeviceState {
  uint8_t raw[kDaikin216StateLength];
  uint8_t manualTemperature = kMinTemperature;
  uint8_t manualFan = kDaikinFanAuto;
  bool led = false;
};

struct ReceivedIr {
  bool received = false;
  decode_type_t protocol = UNKNOWN;
  std::string code = "0x0";
  uint16_t bits = 0;
  bool overflow = false;
  bool stateApplied = false;
};

struct PatchResult {
  int status;
  const char* error;
  bool acUpdate;
};

void initializeDeviceState(DeviceState& state);
// Pure staging: never mutates current, LEDs, or hardware. Ignore next on error.
PatchResult stageDevicePatch(const DeviceState& current, const cJSON* patch,
                             DeviceState& next);
void recordReceivedIr(DeviceState& state, ReceivedIr& last,
                      const decode_results& capture);
// Caller releases the returned buffer with cJSON_free(). nullptr means allocation failure.
char* serializeDeviceState(const DeviceState& state, const ReceivedIr& last,
                           bool sent);
