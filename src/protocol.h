// SPDX-FileCopyrightText: 2026 Joel Winarske
// SPDX-License-Identifier: Apache-2.0
#pragma once
// Carlinkit "Auto Box" (1314:1520/1521) framed bulk protocol.
// Ported from rhysmorgan134/node-CarPlay (src/modules/messages). All multi-byte
// fields are little-endian. Every message on the wire is a 16-byte header
// optionally followed by a payload of `length` bytes.
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace ck {

constexpr uint32_t kMagic = 0x55aa55aa;
constexpr size_t kHeaderLen = 16;

enum class MessageType : uint32_t {
  Open = 0x01,
  Plugged = 0x02,
  Phase = 0x03,
  Unplugged = 0x04,
  Touch = 0x05,
  VideoData = 0x06,
  AudioData = 0x07,
  Command = 0x08,
  LogoType = 0x09,
  BluetoothAddress = 0x0a,
  BluetoothPIN = 0x0c,
  BluetoothDeviceName = 0x0d,
  WifiDeviceName = 0x0e,
  DisconnectPhone = 0x0f,
  BluetoothPairedList = 0x12,
  ManufacturerInfo = 0x14,
  CloseDongle = 0x15,
  MultiTouch = 0x17,
  HiCarLink = 0x18,
  BoxSettings = 0x19,
  MediaData = 0x2a,
  SendFile = 0x99,
  HeartBeat = 0xaa,
  SoftwareVersion = 0xcc,
};

// Command values (MessageType::Command payload, u32). Subset we use + notable
// ones.
enum class Command : uint32_t {
  Invalid = 0,
  StartRecordAudio = 1,
  StopRecordAudio = 2,
  RequestHostUI = 3,
  Siri = 5,
  Mic = 7,
  BoxMic = 15,
  EnableNightMode = 16,
  DisableNightMode = 17,
  AudioTransferOn = 22,
  AudioTransferOff = 23,
  Wifi24g = 24,
  Wifi5g = 25,
  Frame = 12,
  Left = 100,        // knob turn left
  Right = 101,       // knob turn right
  StickLeft = 111,   // stick tilt left  (verified on hardware)
  StickRight = 112,  // stick tilt right (verified on hardware)
  Up = 113,          // stick tilt up    (verified on hardware)
  Down = 114,        // stick tilt down  (verified on hardware)
  Select = 104,      // stick/knob press (verified; 105 = release, unused)
  Back = 106,
  Home = 200,
  Play = 201,
  Pause = 202,
  PlayPause = 203,
  NextTrack = 204,
  PrevTrack = 205,
  AcceptPhone = 300,
  RejectPhone = 301,
  RequestVideoFocus = 500,
  ReleaseVideoFocus = 501,
  WifiEnable = 1000,
  AutoConnectEnable = 1001,
  WifiConnect = 1002,
  ScanningDevice = 1003,
  DeviceFound = 1004,
  DeviceNotFound = 1005,
  ConnectDeviceFailed = 1006,
  BtConnected = 1007,
  BtDisconnected = 1008,
  WifiConnected = 1009,
  WifiDisconnected = 1010,
  BtPairStart = 1011,
  WifiPair = 1012,
};

enum class PhoneType : uint32_t {
  AndroidMirror = 1,
  CarPlay = 3,
  iPhoneMirror = 4,
  AndroidAuto = 5,
  HiCar = 6,
};

// AudioData control sub-commands (1-byte payload after the 12-byte audio
// header).
enum class AudioCommand : int {
  OutputStart = 1,
  OutputStop = 2,
  InputConfig = 3,
  PhonecallStart = 4,
  PhonecallStop = 5,
  NaviStart = 6,
  NaviStop = 7,
  SiriStart = 8,
  SiriStop = 9,
  MediaStart = 10,
  MediaStop = 11,
  AlertStart = 12,
  AlertStop = 13,
};

// Dongle "files" written via SendFile; the path selects the setting.
namespace file {
constexpr const char* kDpi = "/tmp/screen_dpi";
constexpr const char* kNightMode = "/tmp/night_mode";
constexpr const char* kHandDrive = "/tmp/hand_drive_mode";
constexpr const char* kChargeMode = "/tmp/charge_mode";
constexpr const char* kBoxName = "/etc/box_name";
constexpr const char* kAndroidWorkMode = "/etc/android_work_mode";
// OEM launcher icon/label for the dongle's own tile (see send_oem_icon).
constexpr const char* kAirplayConf = "/etc/airplay.conf";
constexpr const char* kOemIcon = "/etc/oem_icon.png";
constexpr const char* kIcon120 = "/etc/icon_120x120.png";
constexpr const char* kIcon180 = "/etc/icon_180x180.png";
constexpr const char* kIcon256 = "/etc/icon_256x256.png";
}  // namespace file

struct DongleConfig {
  uint32_t width = 800;
  uint32_t height = 640;
  uint32_t fps = 20;
  uint32_t dpi = 160;
  uint32_t format = 5;
  uint32_t iBoxVersion = 2;
  uint32_t packetMax = 49152;
  uint32_t phoneWorkMode = 2;
  uint32_t hand = 0;  // drivePosition: 0=LHD 1=RHD
  uint32_t mediaDelay = 300;
  uint32_t aaWidth = 0;   // Android Auto canvas; 0 => use width/height
  uint32_t aaHeight = 0;  // Android Auto canvas; 0 => use width/height
  uint32_t gnssCapability =
      0;                       // 0 = none; advertise only with a real GNSS feed
  uint32_t dashboardInfo = 1;  // 1 = offer the CarPlay Dashboard
  uint32_t useBtPhone = 0;     // 0 = calls over the projection link
  uint32_t hiCarConnectMode = 0;
  bool nightMode = false;
  bool audioTransferMode = false;
  bool wifi5g = true;
  bool boxMic = false;  // false => OS mic
  std::string boxName = "nodePlay";
};

// ── little-endian helpers ────────────────────────────────────────────────
inline void put_u32(std::vector<uint8_t>& b, uint32_t v) {
  b.push_back(v & 0xff);
  b.push_back((v >> 8) & 0xff);
  b.push_back((v >> 16) & 0xff);
  b.push_back((v >> 24) & 0xff);
}
inline uint32_t get_u32(const uint8_t* p) {
  return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) |
         (uint32_t(p[3]) << 24);
}
inline float get_f32(const uint8_t* p) {
  float f;
  uint32_t u = get_u32(p);
  std::memcpy(&f, &u, 4);
  return f;
}

// ── header ───────────────────────────────────────────────────────────────
struct Header {
  uint32_t length;
  MessageType type;

  // Parse a 16-byte header; returns false on bad magic or type-check.
  static bool parse(const uint8_t* d, Header& out) {
    if (get_u32(d) != kMagic)
      return false;
    out.length = get_u32(d + 4);
    uint32_t t = get_u32(d + 8);
    uint32_t check = get_u32(d + 12);
    if (check != ((~t) & 0xffffffffu))
      return false;
    out.type = static_cast<MessageType>(t);
    return true;
  }
};

inline void append_header(std::vector<uint8_t>& b,
                          MessageType type,
                          uint32_t payloadLen) {
  put_u32(b, kMagic);
  put_u32(b, payloadLen);
  put_u32(b, static_cast<uint32_t>(type));
  put_u32(b, (~static_cast<uint32_t>(type)) & 0xffffffffu);
}

// ── message builders (return full wire frames ready for bulk OUT) ─────────
inline std::vector<uint8_t> frame(MessageType type,
                                  const std::vector<uint8_t>& payload = {}) {
  std::vector<uint8_t> b;
  b.reserve(kHeaderLen + payload.size());
  append_header(b, type, static_cast<uint32_t>(payload.size()));
  b.insert(b.end(), payload.begin(), payload.end());
  return b;
}

// SendFile: nameLen(u32) + name + '\0', then contentLen(u32) + content.
inline std::vector<uint8_t> send_file(const char* path,
                                      const uint8_t* content,
                                      size_t len) {
  std::vector<uint8_t> p;
  std::string name(path);
  name.push_back('\0');
  put_u32(p, static_cast<uint32_t>(name.size()));
  p.insert(p.end(), name.begin(), name.end());
  put_u32(p, static_cast<uint32_t>(len));
  p.insert(p.end(), content, content + len);
  return frame(MessageType::SendFile, p);
}
inline std::vector<uint8_t> send_number(const char* path, uint32_t value) {
  std::vector<uint8_t> v;
  put_u32(v, value);
  return send_file(path, v.data(), v.size());
}
inline std::vector<uint8_t> send_string(const char* path,
                                        const std::string& s) {
  return send_file(path, reinterpret_cast<const uint8_t*>(s.data()), s.size());
}

// Set the dongle's OEM launcher icon and label (the tile the box presents as a
// CarPlay accessory — not the in-CarPlay "My Car" button, which iOS renders).
// `png`/`len` is a PNG image; `label` (optional) is the text under the icon.
// Returns the wire frames to send in order: the airplay.conf that enables the
// icon, then the image written to each path the dongle reads.
inline std::vector<std::vector<uint8_t>> send_oem_icon(
    const uint8_t* png,
    size_t len,
    const std::string& label = "",
    const std::string& name = "AutoBox",
    const std::string& model = "Magic-Car-Link-1.00") {
  std::vector<std::vector<uint8_t>> msgs;
  std::string conf = "oemIconVisible = 1\nname = " + name +
                     "\nmodel = " + model +
                     "\noemIconPath = " + file::kOemIcon + "\n";
  if (!label.empty())
    conf += "oemIconLabel = " + label + "\n";
  msgs.push_back(send_string(file::kAirplayConf, conf));
  for (const char* path :
       {file::kOemIcon, file::kIcon120, file::kIcon180, file::kIcon256})
    msgs.push_back(send_file(path, png, len));
  return msgs;
}

inline std::vector<uint8_t> send_command(Command c) {
  std::vector<uint8_t> p;
  put_u32(p, static_cast<uint32_t>(c));
  return frame(MessageType::Command, p);
}
inline std::vector<uint8_t> send_open(const DongleConfig& c) {
  std::vector<uint8_t> p;
  put_u32(p, c.width);
  put_u32(p, c.height);
  put_u32(p, c.fps);
  put_u32(p, c.format);
  put_u32(p, c.packetMax);
  put_u32(p, c.iBoxVersion);
  put_u32(p, c.phoneWorkMode);
  return frame(MessageType::Open, p);
}
// BoxSettings: ASCII JSON payload. syncTime is epoch-ms supplied by caller.
// Android Auto canvas falls back to the box resolution when aaWidth/aaHeight
// are unset. Feature flags carry conservative defaults (see DongleConfig).
inline std::vector<uint8_t> send_box_settings(const DongleConfig& c,
                                              uint64_t syncTimeMs) {
  const uint32_t aaW = c.aaWidth != 0 ? c.aaWidth : c.width;
  const uint32_t aaH = c.aaHeight != 0 ? c.aaHeight : c.height;
  std::string json =
      "{\"mediaDelay\":" + std::to_string(c.mediaDelay) +
      ",\"syncTime\":" + std::to_string(syncTimeMs) +
      ",\"androidAutoSizeW\":" + std::to_string(aaW) +
      ",\"androidAutoSizeH\":" + std::to_string(aaH) +
      ",\"drivePosition\":" + std::to_string(c.hand) +
      ",\"HiCarConnectMode\":" + std::to_string(c.hiCarConnectMode) +
      ",\"GNSSCapability\":" + std::to_string(c.gnssCapability) +
      ",\"DashboardInfo\":" + std::to_string(c.dashboardInfo) +
      ",\"UseBTPhone\":" + std::to_string(c.useBtPhone) + "}";
  std::vector<uint8_t> p(json.begin(), json.end());
  return frame(MessageType::BoxSettings, p);
}
inline std::vector<uint8_t> heartbeat() {
  return frame(MessageType::HeartBeat);
}

// Microphone audio to the dongle: 12-byte audio header (decodeType=5 => 16kHz
// mono, volume=0.0, audioType=3) followed by S16LE PCM.
inline std::vector<uint8_t> send_audio(const int16_t* pcm, size_t samples) {
  std::vector<uint8_t> p;
  put_u32(p, 5);  // decodeType 5: 16000 Hz, mono
  put_u32(p, 0);  // volume 0.0f (bit pattern)
  put_u32(p, 3);  // audioType 3
  const auto* b = reinterpret_cast<const uint8_t*>(pcm);
  p.insert(p.end(), b, b + samples * sizeof(int16_t));
  return frame(MessageType::AudioData, p);
}

enum class MultiTouchAction : uint32_t {
  Down = 0,
  Move = 1,
  Up = 2,
};

struct TouchPoint {
  float x;
  float y;
  MultiTouchAction action;
  // Stable finger index (0-4) for the lifetime of this contact.
  uint32_t id;
};

inline constexpr size_t kMaxMultiTouchPoints = 5;

inline void put_f32(std::vector<uint8_t>& b, float v) {
  uint32_t u = 0;
  std::memcpy(&u, &v, 4);
  put_u32(b, u);
}

enum class SingleTouchAction : uint32_t {
  Down,
  Move,
  Up,
};

struct SingleTouchPoint {
  float x;
  float y;
  SingleTouchAction action;
};

inline std::vector<uint8_t> send_single_touch(const SingleTouchPoint& point) {
  const auto clamp01 = [](float v) {
    return v < 0.f ? 0.f : (v > 1.f ? 1.f : v);
  };
  const uint32_t action =
      point.action == SingleTouchAction::Down
          ? 14
          : point.action == SingleTouchAction::Up ? 16 : 15;
  std::vector<uint8_t> p;
  p.reserve(16);
  put_u32(p, action);
  put_u32(p, static_cast<uint32_t>(clamp01(point.x) * 10000.f));
  put_u32(p, static_cast<uint32_t>(clamp01(point.y) * 10000.f));
  put_u32(p, 0);
  return frame(MessageType::Touch, p);
}

inline std::vector<uint8_t> send_multitouch(
    const std::vector<TouchPoint>& points) {
  auto clamp01 = [](float v) { return v < 0.f ? 0.f : (v > 1.f ? 1.f : v); };
  std::vector<uint8_t> p;
  p.reserve(points.size() * 16);
  for (const auto& pt : points) {
    put_f32(p, clamp01(pt.x));
    put_f32(p, clamp01(pt.y));
    put_u32(p, static_cast<uint32_t>(pt.action));
    put_u32(p, pt.id);
  }
  return frame(MessageType::MultiTouch, p);
}


}  // namespace ck
