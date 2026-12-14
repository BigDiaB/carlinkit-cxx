// SPDX-FileCopyrightText: 2026 Joel Winarske
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <linux/input-event-codes.h>

#include <cstdint>
#include <functional>

#include "protocol.h"

namespace ck {

inline bool dispatch_rotary_key(
    uint32_t key,
    bool pressed,
    const std::function<void(Command)>& send_cmd) {
  if (!send_cmd)
    return false;

  switch (key) {
    case KEY_LEFT:
      if (pressed)
        send_cmd(Command::Left);
      return true;
    case KEY_RIGHT:
      if (pressed)
        send_cmd(Command::Right);
      return true;
    case KEY_UP:
      if (pressed)
        send_cmd(Command::Up);
      return true;
    case KEY_DOWN:
      if (pressed)
        send_cmd(Command::Down);
      return true;
    case KEY_ENTER:
    case KEY_KPENTER:
    case BTN_SELECT:
      send_cmd(pressed ? Command::SelectDown : Command::SelectUp);
      return true;
    case KEY_BACK:
    case KEY_BACKSPACE:
      if (pressed)
        send_cmd(Command::Back);
      return true;
    case KEY_HOMEPAGE:
    case KEY_HOME:
      if (pressed)
        send_cmd(Command::Home);
      return true;
    case KEY_PLAYPAUSE:
      if (pressed)
        send_cmd(Command::PlayPause);
      return true;
    case KEY_NEXTSONG:
      if (pressed)
        send_cmd(Command::NextTrack);
      return true;
    case KEY_PREVIOUSSONG:
      if (pressed)
        send_cmd(Command::PrevTrack);
      return true;
    default:
      return false;
  }
}

}  // namespace ck
