// SPDX-FileCopyrightText: 2026 Joel Winarske
// SPDX-License-Identifier: Apache-2.0
#pragma once
// Tracks contacts and builds complete multi-touch snapshots for each input
// frame, including a final Up record before a contact is removed.
#include <algorithm>
#include <cstdint>
#include <limits>
#include <optional>
#include <vector>

#include "protocol.h"

namespace ck {

inline constexpr int64_t kPointerTouchKey =
    std::numeric_limits<int64_t>::min();

class SingleTouchTracker {
  struct Contact {
    int64_t key;
    float x;
    float y;
  };

 public:
  bool down(int64_t key, float x, float y, SingleTouchPoint& event) {
    auto it = find(key);
    if (it != contacts_.end())
      return false;
    const bool is_primary = contacts_.empty() && !primary_.has_value();
    contacts_.push_back(Contact{key, x, y});
    if (!is_primary)
      return false;
    primary_ = key;
    event = SingleTouchPoint{x, y, SingleTouchAction::Down};
    return true;
  }

  bool move(int64_t key, float x, float y) {
    auto it = find(key);
    if (it == contacts_.end())
      return false;
    it->x = x;
    it->y = y;
    if (primary_ != key)
      return false;
    dirty_ = true;
    return true;
  }

  bool up(int64_t key, SingleTouchPoint& event) {
    auto it = find(key);
    if (it == contacts_.end())
      return false;
    const bool is_primary = primary_ == key;
    if (is_primary) {
      event = SingleTouchPoint{it->x, it->y, SingleTouchAction::Up};
      primary_.reset();
      dirty_ = false;
    }
    contacts_.erase(it);
    return is_primary;
  }

  bool cancel_all(SingleTouchPoint& event) {
    bool sent_up = false;
    if (primary_) {
      auto it = find(*primary_);
      if (it != contacts_.end()) {
        event = SingleTouchPoint{it->x, it->y, SingleTouchAction::Up};
        sent_up = true;
      }
    }
    contacts_.clear();
    primary_.reset();
    dirty_ = false;
    return sent_up;
  }

  bool take_move(SingleTouchPoint& event) {
    if (!dirty_ || !primary_)
      return false;
    auto it = find(*primary_);
    dirty_ = false;
    if (it == contacts_.end())
      return false;
    event = SingleTouchPoint{it->x, it->y, SingleTouchAction::Move};
    return true;
  }

  [[nodiscard]] bool has(int64_t key) const {
    return find(key) != contacts_.end();
  }

 private:
  std::vector<Contact>::iterator find(int64_t key) {
    return std::find_if(contacts_.begin(), contacts_.end(),
                        [key](const Contact& contact) {
                          return contact.key == key;
                        });
  }

  std::vector<Contact>::const_iterator find(int64_t key) const {
    return std::find_if(contacts_.begin(), contacts_.end(),
                        [key](const Contact& contact) {
                          return contact.key == key;
                        });
  }

  std::vector<Contact> contacts_;
  std::optional<int64_t> primary_;
  bool dirty_ = false;
};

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
    if (it != contacts_.end()) {  // duplicate Down: update in place
      it->x = x;
      it->y = y;
    } else {
      if (contacts_.size() >= kMaxMultiTouchPoints)
        return false;
      contacts_.push_back(
          Contact{key, lowest_free_id(), x, y, MultiTouchAction::Down});
      it = contacts_.end() - 1;
    }
    dirty_ = true;
    return true;
  }

  void move(int64_t key, float x, float y) {
    auto it = find(key);
    if (it == contacts_.end() || it->action == MultiTouchAction::Up)
      return;
    it->x = x;
    it->y = y;
    if (it->action != MultiTouchAction::Down)
      it->action = MultiTouchAction::Move;
    dirty_ = true;
  }

  bool up(int64_t key) {
    auto it = find(key);
    if (it == contacts_.end() || it->action == MultiTouchAction::Up)
      return false;
    for (auto current = contacts_.begin(); current != contacts_.end();
         ++current) {
      if (current != it && current->action != MultiTouchAction::Up)
        current->action = MultiTouchAction::Move;
    }
    it->action = MultiTouchAction::Up;
    dirty_ = true;
    return true;
  }

  // Touch cancelled by the compositor / libinput: lift every contact.
  void cancel_all() {
    for (auto& contact : contacts_)
      contact.action = MultiTouchAction::Up;
    dirty_ = !contacts_.empty();
  }

  [[nodiscard]] bool has(int64_t key) const {
    return find(key) != contacts_.end();
  }
  [[nodiscard]] bool empty() const { return contacts_.empty(); }

  // Every changed frame carries all active contacts plus any pending Up records.
  bool take_multi(std::vector<TouchPoint>& out) {
    if (!dirty_ || contacts_.empty())
      return false;
    dirty_ = false;
    out.clear();
    for (const auto& contact : contacts_)
      out.push_back(
          TouchPoint{contact.x, contact.y, contact.action, contact.id});
    contacts_.erase(
        std::remove_if(contacts_.begin(), contacts_.end(),
                       [](const Contact& contact) {
                         return contact.action == MultiTouchAction::Up;
                       }),
        contacts_.end());
    for (auto& contact : contacts_)
      contact.action = MultiTouchAction::Move;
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
