// SPDX-FileCopyrightText: 2026 Joel Winarske
// SPDX-License-Identifier: Apache-2.0
#pragma once
// Touchscreen output with switchable wire variants, to find out which
// multi-touch encoding the dongle accepts. Cycle at runtime:
//   F8 = next variant, F7 = previous variant (logged to stdout).
// Start variant: CARLINKIT_MT_VARIANT=<n>. Variant 0 = plain single-touch.
//
// Variants (transport x action codes x id base):
//   0          single-touch 0x05, first finger only (known good)
//   1..12      0x17 float frames: {batch, per-contact} x
//              {codes up0/down1/move2, secondary 5/6, codes 14/15/16} x
//              {id base 0, 1}
//   13..14     0x05 per contact, finger id in the flags field, id base 0 / 1
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <string>
#include <vector>
#include <linux/input-event-codes.h>

#include "protocol.h"
#include "touch_tracker.h"

namespace ck {

struct TouchVariant {
  enum class Transport { Single05, Batch17, Split17, PerContact05Flags };
  enum class Codes { Normal, Pointer56, Touch141516 };
  Transport transport = Transport::Single05;
  Codes codes = Codes::Normal;
  uint32_t id_base = 0;

  [[nodiscard]] std::string name() const {
    std::string s;
    switch (transport) {
      case Transport::Single05:
        return "0x05 single-touch, first finger only";
      case Transport::Batch17:
        s = "0x17 batch (all contacts in one message)";
        break;
      case Transport::Split17:
        s = "0x17 one message per contact";
        break;
      case Transport::PerContact05Flags:
        s = "0x05 per contact, id in flags field";
        break;
    }
    if (transport != Transport::PerContact05Flags) {
      switch (codes) {
        case Codes::Normal:
          s += ", codes up0/down1/move2";
          break;
        case Codes::Pointer56:
          s += ", 2nd+ finger down=5 up=6";
          break;
        case Codes::Touch141516:
          s += ", codes down14/move15/up16";
          break;
      }
    }
    return s + ", id base " + std::to_string(id_base);
  }
};

inline std::vector<TouchVariant> make_touch_variants() {
  using T = TouchVariant::Transport;
  using C = TouchVariant::Codes;
  std::vector<TouchVariant> v;
  v.push_back({T::Single05, C::Normal, 0});
  for (T t : {T::Batch17, T::Split17})
    for (C c : {C::Normal, C::Pointer56, C::Touch141516})
      for (uint32_t base : {0u, 1u})
        v.push_back({t, c, base});
  for (uint32_t base : {0u, 1u})
    v.push_back({T::PerContact05Flags, C::Normal, base});
  return v;
}

class TouchOutput {
 public:
  using SingleFn = std::function<void(float x, float y, TouchAction a)>;
  using FrameFn = std::function<void(std::vector<uint8_t>)>;

  TouchOutput() : variants_(make_touch_variants()) {
    if (const char* v = std::getenv("CARLINKIT_MT_VARIANT"); v != nullptr)
      idx_ = static_cast<size_t>(std::strtoul(v, nullptr, 10)) %
             variants_.size();
  }

  void set_single_sender(SingleFn fn) { single_ = std::move(fn); }
  void set_frame_sender(FrameFn fn) { frame_ = std::move(fn); }
  void set_debug(bool on) { debug_ = on; }

  void announce() const {
    std::fprintf(stdout, "[touch] variant %zu/%zu: %s\n", idx_,
                 variants_.size() - 1, variants_[idx_].name().c_str());
  }

  // P = next, O = previous. Returns true if the key was consumed.
  bool handle_key(uint32_t key, bool pressed) {
    if (key != KEY_O && key != KEY_P)
      return false;
    if (pressed) {
      tracker_.cancel_all();
      tracker_ = TouchTracker{};  // drop contacts; no stale state in new mode
      const size_t n = variants_.size();
      idx_ = (key == KEY_P) ? (idx_ + 1) % n : (idx_ + n - 1) % n;
      announce();
    }
    return true;
  }

  void down(int32_t k, float x, float y) { tracker_.down(k, x, y); }
  void move(int32_t k, float x, float y) { tracker_.move(k, x, y); }
  void up(int32_t k) { tracker_.up(k); }
  void cancel_all() { tracker_.cancel_all(); }
  [[nodiscard]] bool has(int32_t k) const { return tracker_.has(k); }

  // Send the pending state as one input frame. Returns the primary contact's
  // position/action when the single-touch variant sent it (for callers that
  // track the last point), otherwise nothing.
  void flush() {
    const TouchVariant& v = variants_[idx_];
    if (v.transport == TouchVariant::Transport::Single05) {
      float x = 0.f, y = 0.f;
      TouchAction a = TouchAction::Move;
      if (tracker_.take_single(x, y, a)) {
        log_single(x, y, a);
        if (single_)
          single_(x, y, a);
      }
      return;
    }
    std::vector<TouchPoint> pts;
    if (!tracker_.take_multi(pts) || !frame_)
      return;
    if (debug_) {
      std::fprintf(stdout, "[touch] frame, %zu contact(s):", pts.size());
      for (const auto& p : pts)
        std::fprintf(stdout, " [id=%u act=%u %.3f,%.3f]", p.id,
                     static_cast<unsigned>(p.action), p.x, p.y);
      std::fprintf(stdout, "\n");
    }
    switch (v.transport) {
      case TouchVariant::Transport::Batch17:
        frame_(send_multitouch(map17(pts, v)));
        break;
      case TouchVariant::Transport::Split17:
        for (const auto& p : map17(pts, v))
          frame_(send_multitouch({p}));
        break;
      case TouchVariant::Transport::PerContact05Flags:
        for (const auto& p : pts) {
          TouchAction a = p.action == MultiTouchAction::Down
                              ? TouchAction::Down
                              : (p.action == MultiTouchAction::Up
                                     ? TouchAction::Up
                                     : TouchAction::Move);
          frame_(send_touch(p.x, p.y, a, p.id + v.id_base));
        }
        break;
      case TouchVariant::Transport::Single05:
        break;
    }
  }

 private:
  static std::vector<TouchPoint> map17(std::vector<TouchPoint> pts,
                                       const TouchVariant& v) {
    for (auto& p : pts) {
      const bool secondary = p.id != 0;
      uint32_t code = static_cast<uint32_t>(p.action);  // up0/down1/move2
      switch (v.codes) {
        case TouchVariant::Codes::Normal:
          break;
        case TouchVariant::Codes::Pointer56:
          if (secondary && p.action == MultiTouchAction::Down)
            code = 5;
          else if (secondary && p.action == MultiTouchAction::Up)
            code = 6;
          break;
        case TouchVariant::Codes::Touch141516:
          code = p.action == MultiTouchAction::Down
                     ? 14
                     : (p.action == MultiTouchAction::Up ? 16 : 15);
          break;
      }
      p.action = static_cast<MultiTouchAction>(code);
      p.id += v.id_base;
    }
    return pts;
  }

  void log_single(float x, float y, TouchAction a) const {
    if (debug_)
      std::fprintf(stdout, "[touch] ->0x05 act=%u %.3f,%.3f\n",
                   static_cast<unsigned>(a), x, y);
  }

  std::vector<TouchVariant> variants_;
  size_t idx_ = 0;
  TouchTracker tracker_;
  SingleFn single_;
  FrameFn frame_;
  bool debug_ = false;
};

}  // namespace ck
