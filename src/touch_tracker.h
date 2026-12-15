// SPDX-FileCopyrightText: 2026 Joel Winarske
// SPDX-License-Identifier: Apache-2.0
#pragma once
// Tracks the active contacts of a touchscreen and reports the primary (first)
// finger as single-touch (0x05). Further fingers are tracked so that they are
// ignored cleanly until they lift, and a primary lift hands over to the next
// new touch.
//
// Multi-touch encodings are being explored via TouchOutput (touch_variants.h);
// the tracker only holds the contact state and hands out frames.
#include <cstdint>
#include <map>
#include <optional>
#include <vector>

#include "protocol.h"

namespace ck {

class TouchTracker {
 public:
  // `key` identifies a contact on the input side (libinput slot / wl_touch id).
  void down(int32_t key, float x, float y) {
    auto it = contacts_.find(key);
    if (it != contacts_.end()) {  // duplicate Down: re-announce, keep the id
      it->second.x = x;
      it->second.y = y;
      it->second.action = MultiTouchAction::Down;
    } else {
      const uint32_t id = lowest_free_id();  // before inserting the new key
      contacts_.emplace(key, TouchPoint{x, y, MultiTouchAction::Down, id});
    }
    if (!primary_)
      primary_ = key;
    dirty_ = true;
  }

  void move(int32_t key, float x, float y) {
    auto it = contacts_.find(key);
    if (it == contacts_.end())
      return;
    it->second.x = x;
    it->second.y = y;
    if (it->second.action != MultiTouchAction::Down)  // keep unsent Down
      it->second.action = MultiTouchAction::Move;
    dirty_ = true;
  }

  void up(int32_t key) {
    auto it = contacts_.find(key);
    if (it == contacts_.end())
      return;
    it->second.action = MultiTouchAction::Up;
    dirty_ = true;
  }

  // Touch cancelled by the compositor / libinput: lift every contact.
  void cancel_all() {
    for (auto& [key, pt] : contacts_)
      pt.action = MultiTouchAction::Up;
    if (!contacts_.empty())
      dirty_ = true;
  }

  [[nodiscard]] bool has(int32_t key) const {
    return contacts_.find(key) != contacts_.end();
  }
  [[nodiscard]] bool empty() const { return contacts_.empty(); }

  // Multi-touch frame: ALL contacts with their pending action; lifted ones
  // are removed afterwards, the others become Move.
  bool take_multi(std::vector<TouchPoint>& out) {
    if (!dirty_ || contacts_.empty())
      return false;
    dirty_ = false;
    out.clear();
    for (auto it = contacts_.begin(); it != contacts_.end();) {
      out.push_back(it->second);
      if (it->second.action == MultiTouchAction::Up) {
        it = contacts_.erase(it);
      } else {
        it->second.action = MultiTouchAction::Move;
        ++it;
      }
    }
    if (contacts_.empty())
      primary_.reset();
    return true;
  }

  // Single-touch (0x05): only the primary (first) contact is reported; any
  // further fingers are tracked but ignored until they lift. (Multi-touch is
  // not implemented yet, see README.)
  bool take_single(float& x, float& y, TouchAction& action) {
    if (!dirty_ || contacts_.empty())
      return false;
    dirty_ = false;
    bool have = false;
    for (auto it = contacts_.begin(); it != contacts_.end();) {
      const bool is_primary = primary_ && it->first == *primary_;
      if (is_primary) {
        x = it->second.x;
        y = it->second.y;
        switch (it->second.action) {
          case MultiTouchAction::Down:
            action = TouchAction::Down;
            break;
          case MultiTouchAction::Move:
            action = TouchAction::Move;
            break;
          case MultiTouchAction::Up:
            action = TouchAction::Up;
            break;
        }
        have = true;
      }
      if (it->second.action == MultiTouchAction::Up) {
        if (is_primary)
          primary_.reset();
        it = contacts_.erase(it);
      } else {
        it->second.action = MultiTouchAction::Move;
        ++it;
      }
    }
    return have;
  }

 private:
  uint32_t lowest_free_id() const {
    for (uint32_t id = 0;; ++id) {
      bool used = false;
      for (const auto& [key, pt] : contacts_) {
        if (pt.id == id) {
          used = true;
          break;
        }
      }
      if (!used)
        return id;
    }
  }

  std::map<int32_t, TouchPoint> contacts_;
  std::optional<int32_t> primary_;
  bool dirty_ = false;
};

}  // namespace ck
