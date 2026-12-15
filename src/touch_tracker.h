// SPDX-FileCopyrightText: 2026 Joel Winarske
// SPDX-License-Identifier: Apache-2.0
#pragma once
// Tracks touchscreen contacts and hands out each pending multi-touch frame.
#include <algorithm>
#include <cstdint>
#include <limits>
#include <vector>

#include "protocol.h"

namespace ck {

inline constexpr int64_t kPointerTouchKey =
    std::numeric_limits<int64_t>::min();

class TouchTracker {
  struct Contact {
    int64_t key;
    uint32_t id;
    float x;
    float y;
    MultiTouchAction action;
  };

  using Contacts = std::vector<Contact>;

 public:
  // `key` identifies a contact on the input side (libinput slot / wl_touch id).
  bool down(int64_t key, float x, float y) {
    auto it = find(key);
    if (it != contacts_.end()) {  // duplicate Down: re-announce in place
      it->x = x;
      it->y = y;
      it->action = MultiTouchAction::Down;
    } else {
      if (contacts_.size() >= kMaxMultiTouchPoints)
        return false;
      contacts_.push_back(
          Contact{key, lowest_free_id(), x, y, MultiTouchAction::Down});
    }
    dirty_ = true;
    return true;
  }

  void move(int64_t key, float x, float y) {
    auto it = find(key);
    if (it == contacts_.end())
      return;
    it->x = x;
    it->y = y;
    if (it->action != MultiTouchAction::Down)  // keep unsent Down
      it->action = MultiTouchAction::Move;
    dirty_ = true;
  }

  void up(int64_t key) {
    auto it = find(key);
    if (it == contacts_.end())
      return;
    it->action = MultiTouchAction::Up;
    dirty_ = true;
  }

  // Touch cancelled by the compositor / libinput: lift every contact.
  void cancel_all() {
    for (auto& contact : contacts_)
      contact.action = MultiTouchAction::Up;
    if (!contacts_.empty())
      dirty_ = true;
  }

  [[nodiscard]] bool has(int64_t key) const {
    return find(key) != contacts_.end();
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
      out.push_back(TouchPoint{it->x, it->y, it->action, it->id});
      if (it->action == MultiTouchAction::Up) {
        it = contacts_.erase(it);
      } else {
        it->action = MultiTouchAction::Move;
        ++it;
      }
    }
    return true;
  }

 private:
  uint32_t lowest_free_id() const {
    for (uint32_t id = 0; id < kMaxMultiTouchPoints; ++id) {
      const auto used = std::find_if(
          contacts_.begin(), contacts_.end(),
          [id](const Contact& contact) { return contact.id == id; });
      if (used == contacts_.end())
        return id;
    }
    return static_cast<uint32_t>(kMaxMultiTouchPoints);
  }

  Contacts::iterator find(int64_t key) {
    return std::find_if(contacts_.begin(), contacts_.end(),
                        [key](const Contact& contact) {
                          return contact.key == key;
                        });
  }

  Contacts::const_iterator find(int64_t key) const {
    return std::find_if(contacts_.begin(), contacts_.end(),
                        [key](const Contact& contact) {
                          return contact.key == key;
                        });
  }

  Contacts contacts_;
  bool dirty_ = false;
};

}  // namespace ck
