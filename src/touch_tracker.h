// SPDX-FileCopyrightText: 2026 Joel Winarske
// SPDX-License-Identifier: Apache-2.0
#pragma once
// Tracks touchscreen contacts and hands out each pending multi-touch frame.
#include <cstdint>
#include <limits>
#include <map>
#include <vector>

#include "protocol.h"

namespace ck {

inline constexpr int64_t kPointerTouchKey =
    std::numeric_limits<int64_t>::min();

class TouchTracker {
 public:
  // `key` identifies a contact on the input side (libinput slot / wl_touch id).
  void down(int64_t key, float x, float y) {
    auto it = contacts_.find(key);
    if (it != contacts_.end()) {  // duplicate Down: re-announce, keep the id
      it->second.x = x;
      it->second.y = y;
      it->second.action = MultiTouchAction::Down;
    } else {
      const uint32_t id = lowest_free_id();  // before inserting the new key
      contacts_.emplace(key, TouchPoint{x, y, MultiTouchAction::Down, id});
    }
    dirty_ = true;
  }

  void move(int64_t key, float x, float y) {
    auto it = contacts_.find(key);
    if (it == contacts_.end())
      return;
    it->second.x = x;
    it->second.y = y;
    if (it->second.action != MultiTouchAction::Down)  // keep unsent Down
      it->second.action = MultiTouchAction::Move;
    dirty_ = true;
  }

  void up(int64_t key) {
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

  [[nodiscard]] bool has(int64_t key) const {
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
    return true;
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

  std::map<int64_t, TouchPoint> contacts_;
  bool dirty_ = false;
};

}  // namespace ck
