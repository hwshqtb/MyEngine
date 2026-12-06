/// @file scroll_bar_t.cpp
/// @brief scroll_bar_t: the proportional handle, the drag/page/keyboard state machine and the
///        painting through default_style() (see scroll_bar_t.h).

#include "hwshqtb/ui/scroll_bar_t.h"

#include <algorithm>
#include <cstdint>

#include "detail/range_control.h"
#include "hwshqtb/gui/painter_t.h"
#include "hwshqtb/metaobject/register_object.h"
#include "hwshqtb/ui/style_t.h"

namespace hwshqtb::ui {
    scroll_bar_t::scroll_bar_t():
        widget_t(nullptr) {
        set_focus_policy(focus_policy_enum::STRONG_FOCUS);
        set_opaque(true); // the groove fills rect() before the handle is drawn inside it
    }

    scroll_bar_t::scroll_bar_t(widget_t* parent):
        widget_t(parent) {
        set_focus_policy(focus_policy_enum::STRONG_FOCUS);
        set_opaque(true);
    }

    void scroll_bar_t::set_range(int minimum, int maximum) {
        if (!detail::set_range(_minimum, _maximum, _value, minimum, maximum)) {
            return;
        }
        update(); // the handle moved: the frame has to repaint it
        value_changed(_value); // the clamp moved the stored value: state notification
    }

    int scroll_bar_t::minimum() const {
        return _minimum;
    }

    int scroll_bar_t::maximum() const {
        return _maximum;
    }

    void scroll_bar_t::set_value(int value) {
        if (!detail::set_value(_minimum, _maximum, _value, value)) {
            return;
        }
        update(); // the handle is drawn content: the frame has to repaint it
        value_changed(_value); // state notification: the value change is the whole announcement
    }

    int scroll_bar_t::value() const {
        return _value;
    }

    void scroll_bar_t::set_page_step(int step) {
        detail::set_step(_page_step, step);
    }

    int scroll_bar_t::page_step() const {
        return _page_step;
    }

    void scroll_bar_t::set_single_step(int step) {
        detail::set_step(_single_step, step);
    }

    int scroll_bar_t::single_step() const {
        return _single_step;
    }

    void scroll_bar_t::set_orientation(orientation_enum orientation) {
        if (!detail::set_orientation(_orientation, orientation)) {
            return;
        }
        update(); // the groove changes axis: the frame has to repaint it
    }

    orientation_enum scroll_bar_t::orientation() const {
        return _orientation;
    }

    ::hwshqtb::gui::extent_t scroll_bar_t::size_hint() const {
        const style_t& style = default_style();
        return detail::oriented_extent(
            _orientation, style.pixel_metric(pixel_metric_enum::SCROLL_BAR_LENGTH),
            style.pixel_metric(pixel_metric_enum::SCROLL_BAR_THICKNESS));
    }

    int scroll_bar_t::track_length() const {
        const ::hwshqtb::gui::rect_t bounds = rect();
        return _orientation == orientation_enum::HORIZONTAL ? bounds.width() : bounds.height();
    }

    int scroll_bar_t::handle_length() const {
        const int track = track_length();
        if (track <= 0) {
            return 0;
        }
        const style_t& style = default_style();
        const int minimum = std::min(style.pixel_metric(pixel_metric_enum::SCROLL_BAR_MIN_HANDLE), track);
        const std::int64_t range = _maximum - _minimum;
        if (range <= 0) {
            return track; // no range: the handle fills the track
        }
        const std::int64_t page = std::max(0, _page_step);
        const std::int64_t denominator = range + page;
        const int proportional = denominator > 0
            ? static_cast<int>(static_cast<std::int64_t>(track) * page / denominator)
            : 0;
        return std::clamp(proportional, minimum, track);
    }

    int scroll_bar_t::travel() const {
        return std::max(0, track_length() - handle_length());
    }

    int scroll_bar_t::handle_start() const {
        const int range = _maximum - _minimum;
        const int span = travel();
        if (range <= 0 || span <= 0) {
            return 0;
        }
        const int offset = std::clamp(_value - _minimum, 0, range);
        return static_cast<int>(static_cast<std::int64_t>(span) * offset / range);
    }

    int scroll_bar_t::axis_position(::hwshqtb::gui::point_t local) const {
        return _orientation == orientation_enum::HORIZONTAL ? local.x() : local.y();
    }

    int scroll_bar_t::value_from_handle_start(int start) const {
        const int range = _maximum - _minimum;
        const int span = travel();
        if (range <= 0 || span <= 0) {
            return _minimum;
        }
        const int clamped = std::clamp(start, 0, span);
        const std::int64_t mapped =
            (static_cast<std::int64_t>(range) * clamped + span / 2) / span; // nearest value
        return _minimum + static_cast<int>(mapped);
    }

    ::hwshqtb::gui::rect_t scroll_bar_t::handle_rect() const {
        const ::hwshqtb::gui::rect_t bounds = rect();
        const int length = handle_length();
        if (length <= 0) {
            return ::hwshqtb::gui::rect_t{};
        }
        const int start = handle_start();
        if (_orientation == orientation_enum::HORIZONTAL) {
            return ::hwshqtb::gui::rect_t{ bounds.x() + start, bounds.y(), length, bounds.height() };
        }
        return ::hwshqtb::gui::rect_t{ bounds.x(), bounds.y() + start, bounds.width(), length };
    }

    void scroll_bar_t::device_event(::hwshqtb::gui::device_event_t* event) {
        const ::hwshqtb::gui::pointer_t& pointer = event->pointer();
        const bool inside = rect().contains(pointer.position);
        const detail::drag_step_t step = detail::begin_drag_step(
            enabled(), inside, _hovered, _dragging, _down);

        if (step.disabled) {
            if (detail::end_drag_step(step, false, false, false, _hovered, _dragging, _down)) {
                update(); // the appearance changed: record what has to be repainted
            }
            return;
        }

        bool consumed = false;
        const int position = axis_position(pointer.position);
        bool started_drag = false;
        if (pointer.pressed && inside) {
            consumed = true;
            const int start = handle_start();
            const int length = handle_length();
            if (position >= start && position < start + length) {
                // The press landed on the handle: drag it, preserving where it was grabbed. The value
                // is NOT rewritten on this same step: the grab offset already describes the handle's
                // position, and re-deriving the value would round it to the nearest pixel position (a
                // one-pixel drift per grab).
                _dragging = true;
                _drag_offset = position - start;
                started_drag = true;
            }
            else if (position < start) {
                set_value(_value - _page_step); // groove page towards the minimum
            }
            else {
                set_value(_value + _page_step); // groove page towards the maximum
            }
        }
        if (_dragging) {
            consumed = true; // keep the drag while it is held, even away from the bar
            const bool left_held = (pointer.buttons & ::hwshqtb::gui::mouse_button_flag::LEFT)
                != ::hwshqtb::gui::mouse_button_flag::NONE;
            if (left_held && !started_drag) {
                set_value(value_from_handle_start(position - _drag_offset));
            }
        }
        if (pointer.released && _dragging) {
            _dragging = false;
            consumed = true;
            set_value(value_from_handle_start(position - _drag_offset));
        }
        if (detail::end_drag_step(step, pointer.pressed, pointer.released, pointer.pressed && consumed,
                                  _hovered, _dragging, _down)) {
            update(); // hover/press feedback lives in the pixels: repaint this control
        }
        if (consumed) {
            event->accept();
        }
    }

    void scroll_bar_t::input_event(::hwshqtb::gui::input_event_t* event) {
        const ::hwshqtb::gui::input_t& in = event->input();

        if (!enabled() || !focused()) {
            return;
        }

        int target = _value;
        if (!detail::keyboard_target(in.key, _value, _minimum, _maximum, _single_step, _page_step,
                                     false, target)) {
            return;
        }
        event->accept(); // the bar owns these keys, change or not
        if (in.key_pressed) {
            set_value(target);
        }
    }

    void scroll_bar_t::paint_event(paint_event_t* event) {
        ::hwshqtb::gui::painter_t& painter = event->painter();
        const style_t& style = default_style();
        control_state_t state;
        state.enabled = enabled();
        state.hovered = hovered();
        state.pressed = _down;
        state.focused = focused();
        style.draw_control(control_element_enum::SCROLL_BAR_GROOVE, painter, rect(), state);
        const ::hwshqtb::gui::rect_t handle = handle_rect();
        if (!handle.isEmpty()) {
            style.draw_control(control_element_enum::SCROLL_BAR_HANDLE, painter, handle, state);
        }
    }

    META_OBJECT(scroll_bar_t);
    META_REGISTER_WIDGET(scroll_bar_t);
}
