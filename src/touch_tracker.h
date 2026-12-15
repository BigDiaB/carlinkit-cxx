// SPDX-FileCopyrightText: 2026 Joel Winarske
// SPDX-License-Identifier: Apache-2.0
#pragma once
// Tracks touchscreen contacts and creates AutoKit-compatible multi-touch
// events: Down for the first contact, Up for the last, Move for pointer changes.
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
  };

  using Contacts = std::vector<Contact>;

 public:
  // `key` identifies a contact on the input side (libinput slot / wl_touch id).
  bool down(int64_t key, float x, float y, TouchPoint& event) {
    auto it = find(key);
    MultiTouchAction action = MultiTouchAction::Move;
    if (it != contacts_.end()) {  // duplicate Down: update in place
      it->x = x;
      it->y = y;
    } else {
      if (contacts_.size() >= kMaxMultiTouchPoints)
        return false;
      if (contacts_.empty())
        action = MultiTouchAction::Down;
      contacts_.push_back(Contact{key, lowest_free_id(), x, y});
      it = contacts_.end() - 1;
    }
    event = TouchPoint{it->x, it->y, action, it->id};
    return true;
  }

  void move(int64_t key, float x, float y) {
    auto it = find(key);
    if (it == contacts_.end())
      return;
    it->x = x;
    it->y = y;
    dirty_ = true;
  }

  bool up(int64_t key, TouchPoint& event) {
    auto it = find(key);
    if (it == contacts_.end())
      return false;
    const MultiTouchAction action = contacts_.size() == 1
                                        ? MultiTouchAction::Up
                                        : MultiTouchAction::Move;
    event = TouchPoint{it->x, it->y, action, it->id};
    contacts_.erase(it);
    return true;
  }

  // Touch cancelled by the compositor / libinput: lift every contact.
  void cancel_all(std::vector<TouchPoint>& events) {
    events.clear();
    events.reserve(contacts_.size());
    for (const auto& contact : contacts_)
      events.push_back(
          TouchPoint{contact.x, contact.y, MultiTouchAction::Up, contact.id});
    contacts_.clear();
    dirty_ = false;
  }

  [[nodiscard]] bool has(int64_t key) const {
    return find(key) != contacts_.end();
  }
  [[nodiscard]] bool empty() const { return contacts_.empty(); }

  // A move frame carries the current positions of every active contact.
  bool take_multi(std::vector<TouchPoint>& out) {
    if (!dirty_ || contacts_.empty())
      return false;
    dirty_ = false;
    out.clear();
    for (const auto& contact : contacts_)
      out.push_back(
          TouchPoint{contact.x, contact.y, MultiTouchAction::Move, contact.id});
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
