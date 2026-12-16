// SPDX-FileCopyrightText: 2026 Joel Winarske
// SPDX-License-Identifier: Apache-2.0
#pragma once
// Translate drm-cxx libinput events into Carlinkit touch messages.
//
// The video occupies a sub-rectangle (vx,vy,vw,vh) of the display (dw,dh).
// Touch coordinates arrive normalized to the whole display ([0,1]); we remap
// them into the video rect's local [0,1] space (the dongle's touch coordinate
// system) and drop touches outside the video. A pointer (mouse) is supported
// too: relative motion drives a cursor, left button is touch down/up.
#include <linux/input-event-codes.h>
#include <drm-cxx/input/seat.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <cstdio>
#include <mutex>
#include <variant>
#include <vector>

#include "input_rotary.h"
#include "protocol.h"
#include "touch_tracker.h"

namespace ck {

class TouchMapper {
 public:
  using SingleTouchFn = std::function<void(const SingleTouchPoint&)>;
  using MultiTouchFn = std::function<void(const std::vector<TouchPoint>&)>;
  using CmdFn = std::function<void(Command cmd)>;

  // rot_deg is the display rotation (0/90/180/270). The video rect
  // (vx,vy,vw,vh) is in screen space (its extent already swapped for 90/270);
  // touches mapped into it are un-rotated back to the source frame in to_video.
  TouchMapper(int dw,
              int dh,
              int vx,
              int vy,
              int vw,
              int vh,
              int rot_deg = 0)
      : dw_(dw),
        dh_(dh),
        vx_(vx),
        vy_(vy),
        vw_(vw),
        vh_(vh),
        rot_deg_(rot_deg),
        cx_(dw / 2.0),
        cy_(dh / 2.0) {}

  [[nodiscard]] bool quit() const { return quit_; }
  void set_command_sender(CmdFn fn) { send_cmd_ = std::move(fn); }
  void set_single_touch_sender(SingleTouchFn fn) {
    send_single_touch_ = std::move(fn);
  }
  void set_multitouch_enabled(bool enabled) { multitouch_enabled_ = enabled; }
  // Log touch events (slot, mapped position, contact id) to stderr.
  void set_touch_debug(bool on) { touch_debug_ = on; }
  void set_multitouch_sender(MultiTouchFn fn) {
    send_multitouch_ = std::move(fn);
  }

  // Pointer speed multiplier applied to relative mouse motion (the bare
  // libinput deltas feel slow on a large display).
  void set_pointer_gain(double g) { gain_ = g; }
  // Separate, usually higher multiplier used while a button is held (a drag /
  // swipe): the precise free-cursor gain is too slow to fling lists, and a
  // mouse drag is bounded by the cursor reaching the screen edge.
  void set_drag_gain(double g) { drag_gain_ = g; }
  // Touch report rate while dragging (Hz). CarPlay's fling detector expects
  // touchscreen-like rates; a raw ~1000 Hz mouse stream collapses its velocity
  // estimate and kills momentum, so drag motion is coalesced to this rate.
  void set_touch_rate_hz(double hz) {
    if (hz > 0.0)
      touch_interval_ =
          std::chrono::microseconds(static_cast<long>(1.0e6 / hz));
  }

  // Coalesced cursor position for the app to drive a HW cursor once per frame
  // (rather than committing the cursor plane on every motion event). These are
  // read from the render thread while handle() runs on the input thread, so the
  // shared cursor state is mutex-guarded.
  [[nodiscard]] int cursor_x() const {
    std::lock_guard<std::mutex> lk(cur_m_);
    return static_cast<int>(cx_);
  }
  [[nodiscard]] int cursor_y() const {
    std::lock_guard<std::mutex> lk(cur_m_);
    return static_cast<int>(cy_);
  }
  bool take_cursor_dirty() {
    std::lock_guard<std::mutex> lk(cur_m_);
    const bool d = cursor_dirty_;
    cursor_dirty_ = false;
    return d;
  }

  void handle(const drm::input::InputEvent& ev) {
    if (const auto* ke = std::get_if<drm::input::KeyboardEvent>(&ev)) {
      if (ke->pressed && (ke->key == KEY_ESC || ke->key == KEY_Q))
        quit_ = true;
      else
        dispatch_rotary_key(ke->key, ke->pressed, send_cmd_);
      return;
    }
    if (const auto* pe = std::get_if<drm::input::PointerEvent>(&ev)) {
      handle_pointer(*pe);
      return;
    }
    if (const auto* te = std::get_if<drm::input::TouchEvent>(&ev)) {
      handle_touch(*te);
    }
  }

 private:
  // Map display-normalized [0,1] to the video rect's local [0,1]; false if
  // outside the video.
  bool to_video(double ndx, double ndy, float& ox, float& oy) const {
    const double lx = (ndx * dw_ - vx_) / vw_;
    const double ly = (ndy * dh_ - vy_) / vh_;
    if (lx < 0.0 || lx > 1.0 || ly < 0.0 || ly > 1.0)
      return false;
    // (lx,ly) is within the on-screen content rect, which holds the rotated
    // image. Apply the inverse rotation to recover the coordinate in the
    // unrotated video frame — the coordinate system the dongle expects.
    double u = lx;
    double v = ly;
    switch (rot_deg_) {
      case 90:
        u = 1.0 - ly;
        v = lx;
        break;
      case 180:
        u = 1.0 - lx;
        v = 1.0 - ly;
        break;
      case 270:
        u = ly;
        v = 1.0 - lx;
        break;
      default:  // 0 — identity
        break;
    }
    ox = static_cast<float>(u);
    oy = static_cast<float>(v);
    return true;
  }

  // Rotate a relative motion delta from the input frame into the display frame
  // so the cursor tracks the rotated content (mouse-right moves the pointer
  // along the content's rightward axis). The forward rotation here is the
  // inverse of to_video's, so a drag's position still maps back correctly.
  void rotate_delta(double& dx, double& dy) const {
    const double x = dx;
    const double y = dy;
    switch (rot_deg_) {
      case 90:
        dx = y;
        dy = -x;
        break;
      case 180:
        dx = -x;
        dy = -y;
        break;
      case 270:
        dx = -y;
        dy = x;
        break;
      default:  // 0 — identity
        break;
    }
  }

  void emit(MultiTouchAction action, double ndx, double ndy) {
    float x = 0, y = 0;
    if (!to_video(ndx, ndy, x, y)) {
      if (action != MultiTouchAction::Up)
        return;  // ignore presses/moves outside the video area
      x = last_x_;
      y = last_y_;  // release at the last in-bounds point
    } else {
      last_x_ = x;
      last_y_ = y;
    }
    if (!multitouch_enabled_) {
      SingleTouchPoint point{};
      bool send = false;
      switch (action) {
        case MultiTouchAction::Down:
          send = single_touches_.down(kPointerTouchKey, x, y, point);
          break;
        case MultiTouchAction::Move:
          single_touches_.move(kPointerTouchKey, x, y);
          send = single_touches_.take_move(point);
          break;
        case MultiTouchAction::Up:
          send = single_touches_.up(kPointerTouchKey, point);
          break;
      }
      if (send)
        send_single_touch_point(point);
      return;
    }
    switch (action) {
      case MultiTouchAction::Down: {
        if (!touches_.down(kPointerTouchKey, x, y)) {
          if (touch_debug_)
            std::fprintf(stderr,
                         "[touch] pointer ignored: five contacts active\n");
        }
        flush_touch_frame();
        break;
      }
      case MultiTouchAction::Move:
        touches_.move(kPointerTouchKey, x, y);
        flush_touch_frame();
        break;
      case MultiTouchAction::Up: {
        touches_.up(kPointerTouchKey);
        flush_touch_frame();
        break;
      }
    }
  }

  void handle_touch(const drm::input::TouchEvent& te) {
    using T = drm::input::TouchEvent::Type;
    // libinput reports slot -1 for single-contact digitizers: use slot 0.
    const int32_t slot = te.slot >= 0 ? te.slot : 0;
    switch (te.type) {
      case T::Down: {
        float x = 0.f, y = 0.f;
        if (!to_video(te.x, te.y, x, y))
          return;  // finger landed outside the video: ignore this contact
        if (!multitouch_enabled_) {
          SingleTouchPoint point{};
          if (single_touches_.down(slot, x, y, point))
            send_single_touch_point(point);
          break;
        }
        if (!touches_.down(slot, x, y)) {
          if (touch_debug_)
            std::fprintf(
                stderr, "[touch] contact %d ignored: five contacts active\n",
                slot);
        }
        break;
      }
      case T::Motion: {
        if (!multitouch_enabled_) {
          if (!single_touches_.has(slot))
            return;
          float x = 0.f, y = 0.f;
          if (to_video(te.x, te.y, x, y))
            single_touches_.move(slot, x, y);
          break;
        }
        if (!touches_.has(slot))
          return;
        float x = 0.f, y = 0.f;
        if (to_video(te.x, te.y, x, y))
          touches_.move(slot, x, y);
        break;
      }
      case T::Up: {
        if (!multitouch_enabled_) {
          SingleTouchPoint point{};
          if (single_touches_.up(slot, point))
            send_single_touch_point(point);
          break;
        }
        touches_.up(slot);
        break;
      }
      case T::Cancel: {
        if (!multitouch_enabled_) {
          SingleTouchPoint point{};
          if (single_touches_.cancel_all(point))
            send_single_touch_point(point);
          break;
        }
        touches_.cancel_all();
        flush_touch_frame();
        break;
      }
      case T::Frame:
        if (multitouch_enabled_)
          flush_touch_frame();
        else
          flush_single_touch_frame();
        break;
    }
  }

  void flush_touch_frame() {
    std::vector<TouchPoint> points;
    if (!touches_.take_multi(points))
      return;
    send_touch_points(points);
  }

  void flush_single_touch_frame() {
    SingleTouchPoint point{};
    if (single_touches_.take_move(point))
      send_single_touch_point(point);
  }

  void send_single_touch_point(const SingleTouchPoint& point) {
    if (touch_debug_)
      std::fprintf(stdout, "[touch] single action=%u %.3f,%.3f\n",
                   static_cast<unsigned>(point.action), point.x, point.y);
    if (send_single_touch_)
      send_single_touch_(point);
  }

  void send_touch_points(const std::vector<TouchPoint>& points) {
    if (touch_debug_) {
      std::fprintf(stdout, "[touch] frame, %zu contact(s):", points.size());
      for (const auto& point : points)
        std::fprintf(stdout, " [id=%u act=%u %.3f,%.3f]", point.id,
                     static_cast<unsigned>(point.action), point.x, point.y);
      std::fprintf(stdout, "\n");
    }
    if (send_multitouch_)
      send_multitouch_(points);
  }

  void handle_pointer(const drm::input::PointerEvent& pe) {
    if (const auto* m = std::get_if<drm::input::PointerMotionEvent>(&pe)) {
      double lx = 0, ly = 0;
      double ddx = m->dx, ddy = m->dy;
      rotate_delta(ddx, ddy);  // align motion with the rotated display
      {
        std::lock_guard<std::mutex> lk(cur_m_);
        const double g = down_ ? drag_gain_ : gain_;  // faster while dragging
        cx_ = std::clamp(cx_ + ddx * g, 0.0, static_cast<double>(dw_));
        cy_ = std::clamp(cy_ + ddy * g, 0.0, static_cast<double>(dh_));
        cursor_dirty_ = true;
        lx = cx_;
        ly = cy_;
      }
      if (down_) {
        // Coalesce drag motion to a touchscreen-like report rate so CarPlay
        // sees finger-like velocity and registers momentum on release. The
        // cursor itself still updated every event above, so it stays smooth.
        const auto now = std::chrono::steady_clock::now();
        if (now - last_move_ >= touch_interval_) {
          last_move_ = now;
          emit(MultiTouchAction::Move, lx / dw_, ly / dh_);
        }
      }
    } else if (const auto* b =
                   std::get_if<drm::input::PointerButtonEvent>(&pe)) {
      if (b->button != BTN_LEFT)
        return;
      down_ = b->pressed;
      if (b->pressed)  // let the first drag move send immediately
        last_move_ = std::chrono::steady_clock::time_point{};
      emit(b->pressed ? MultiTouchAction::Down : MultiTouchAction::Up, cx_ / dw_,
           cy_ / dh_);
    }
  }

  int dw_, dh_, vx_, vy_, vw_, vh_;
  CmdFn send_cmd_;
  int rot_deg_ = 0;  // display rotation; un-rotates touches in to_video
  double gain_ = 2.5;
  double drag_gain_ =
      5.0;  // while a button is held; tune via CARLINKIT_DRAG_GAIN
  float last_x_ = 0.5F, last_y_ = 0.5F;
  bool down_ = false;  // input-thread only
  // Touchscreen contacts (input-thread only), independent of the mouse state.
  TouchTracker touches_;
  SingleTouchTracker single_touches_;
  SingleTouchFn send_single_touch_;
  MultiTouchFn send_multitouch_;
  bool multitouch_enabled_ = false;
  bool touch_debug_ = false;
  // Drag-motion coalescing (input-thread only). ~90 Hz mimics a touchscreen.
  std::chrono::steady_clock::time_point last_move_{};
  std::chrono::microseconds touch_interval_{11111};
  std::atomic<bool> quit_{false};

  // Shared cursor state: written by handle() on the input thread, read by the
  // render thread via cursor_x()/cursor_y()/take_cursor_dirty().
  mutable std::mutex cur_m_;
  double cx_, cy_;  // pointer cursor in display pixels
  bool cursor_dirty_ = false;
};

}  // namespace ck
