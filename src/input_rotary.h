// SPDX-FileCopyrightText: 2026 Joel Winarske
// SPDX-License-Identifier: Apache-2.0
#pragma once

// ============================================================================
// Carlinkit dongle input commands (CarPlay / Android Auto navigation)
// ============================================================================
// The dongle does not take Linux key codes or HID usages. The host sends a
// MessageType::Command (0x08) with one u32 value (ck::Command, protocol.h);
// the dongle translates it into CarPlay accessory-controller input or Android
// Auto key events. The firmware is closed; values were taken from node-CarPlay,
// pycarplay, mts-pi and confirmed on real hardware where marked.
//
//  Function               Command         Linux key
//  ---------------------  --------------  ---------------------------------
//  Knob turn LEFT         Left       100  KEY_LEFT
//  Knob turn RIGHT        Right      101  KEY_RIGHT
//  Stick tilt UP     (ok) Up         113  KEY_UP
//  Stick tilt DOWN   (ok) Down       114  KEY_DOWN
//  Stick tilt LEFT   (ok) StickLeft  111  KEY_1
//  Stick tilt RIGHT  (ok) StickRight 112  KEY_2
//  Press             (ok) Select     104  KEY_ENTER / KEY_KPENTER / BTN_SELECT
//  Back                   Back       106  KEY_BACK / KEY_BACKSPACE
//  Home                   Home       200  KEY_HOME / KEY_HOMEPAGE
//  Play/Pause, Next, Prev PlayPause 203, NextTrack 204, PrevTrack 205
//                                         KEY_PLAYPAUSE / NEXTSONG / PREVIOUSSONG
//
//  Press is a single command (104): no separate release is sent, so a long
//  press is not distinguishable. 105 (SelectUp) exists but is unused.
//  102/103 ("page" jumps per mts-pi) did nothing here and are not mapped.
//
//  Other Command values (not mapped to keys): Play 201, Pause 202, Siri 5,
//  Mic 7, BoxMic 15, AcceptPhone 300, RejectPhone 301, Night mode 16/17,
//  video focus 500/501, RequestHostUI 3 (dongle: car logo pressed), 1000+ =
//  dongle status events.
//
//  Probe keys F1..F6 send the raw codes 111,112,113,114,102,103 and log them
//  to stderr, to explore the dongle's command set.
// ============================================================================

#include <linux/input-event-codes.h>

#include <cstdint>
#include <cstdio>
#include <functional>

#include "protocol.h"

namespace ck {

inline bool dispatch_rotary_key(
    uint32_t key,
    bool pressed,
    const std::function<void(Command)>& send_cmd) {
  if (!send_cmd)
    return false;

  auto on_press = [&](Command c) {
    if (pressed)
      send_cmd(c);
    return true;
  };

  switch (key) {
    case KEY_LEFT:
      return on_press(Command::Left);
    case KEY_RIGHT:
      return on_press(Command::Right);
    case KEY_UP:
      return on_press(Command::Up);
    case KEY_DOWN:
      return on_press(Command::Down);
    case KEY_1:
      return on_press(Command::StickLeft);
    case KEY_2:
      return on_press(Command::StickRight);
    case KEY_ENTER:
    case KEY_KPENTER:
    case BTN_SELECT:
      return on_press(Command::Select);
    case KEY_BACK:
    case KEY_BACKSPACE:
      return on_press(Command::Back);
    case KEY_HOMEPAGE:
    case KEY_HOME:
      return on_press(Command::Home);
    case KEY_PLAYPAUSE:
      return on_press(Command::PlayPause);
    case KEY_NEXTSONG:
      return on_press(Command::NextTrack);
    case KEY_PREVIOUSSONG:
      return on_press(Command::PrevTrack);
    case KEY_F1:
    case KEY_F2:
    case KEY_F3:
    case KEY_F4:
    case KEY_F5:
    case KEY_F6: {
      static constexpr uint32_t kProbe[] = {111, 112, 113, 114, 102, 103};
      const uint32_t v = kProbe[key - KEY_F1];
      if (pressed) {
        std::fprintf(stderr, "[probe] F%u -> command %u\n", key - KEY_F1 + 1,
                     v);
        send_cmd(static_cast<Command>(v));
      }
      return true;
    }
    default:
      return false;
  }
}

}  // namespace ck
