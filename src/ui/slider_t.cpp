/// @file slider_t.cpp
/// @brief slider_t: the position/value mapping, the drag state machine and the painting through
///        default_style() (see slider_t.h).

#include "hwshqtb/ui/slider_t.h"

#include <algorithm>
#include <cstdint>

#include "detail/range_control.h"
#include "hwshqtb/gui/painter_t.h"
#include "hwshqtb/metaobject/register_object.h"
#include "hwshqtb/ui/style_t.h"

namespace hwshqtb::ui {
    slider_t::slider_t():
        widget_t(nullptr) {
        set_focus_policy(focus_policy_enum::STRONG_FOCUS);
    }

    slider_t::slider_t(widget_t* parent):
        widget_t(parent) {
        set_focus_policy(focus_policy_enum::STRONG_FOCUS);
    }

    void slider_t::set_range(int minimum, int maximum) {
        if (!detail::set_range(_minimum, _maximum, _value, minimum, maximum)) {
            return;
        }
        update(); // the handle moved: the frame has to repaint it
        value_changed(_value); // the clamp moved the stored value: state notification
    }

    int slider_t::minimum() const {
        return _minimum;
    }

    int slider_t::maximum() const {
        return _maximum;
    }

    void slider_t::set_value(int value) {
        if (!detail::set_value(_minimum, _maximum, _value, value)) {
            return;
        }
        update(); // the handle is drawn content: the frame has to repaint it
        value_changed(_value); // state notification: the value change is the whole announcement
    }

    int slider_t::value() const {
        return _value;
    }

    void slider_t::set_single_step(int step) {
        detail::set_step(_single_step, step);
    }

    int slider_t::single_step() const {
        return _single_step;
    }

    void slider_t::set_page_step(int step) {
        detail::set_step(_page_step, step);
    }

    int slider_t::page_step() const {
        return _page_step;
    }

    void slider_t::set_orientation(orientation_enum orientation) {
        if (!detail::set_orientation(_orientation, orientation)) {
            return;
        }
        update(); // the groove changes axis: the frame has to repaint it
    }

    orientation_enum slider_t::orientation() const {
        return _orientation;
    }

    ::hwshqtb::gui::extent_t slider_t::size_hint() const {
        const style_t& style = default_style();
        const int length = style.pixel_metric(pixel_metric_enum::SLIDER_LENGTH);
        const int cross = std::max(style.pixel_metric(pixel_metric_enum::SLIDER_HANDLE_SIZE),
                                   style.pixel_metric(pixel_metric_enum::SLIDER_GROOVE_THICKNESS));
        return detail::oriented_extent(_orientation, length, cross);
    }

    ::hwshqtb::gui::rect_t slider_t::groove_rect() const {
        return detail::centred_groove_rect(
            rect(), default_style().pixel_metric(pixel_metric_enum::SLIDER_GROOVE_THICKNESS),
            _orientation);
    }

    ::hwshqtb::gui::rect_t slider_t::handle_rect() const {
        const style_t& style = default_style();
        const ::hwshqtb::gui::rect_t groove = groove_rect();
        const int handle = style.pixel_metric(pixel_metric_enum::SLIDER_HANDLE_SIZE);
        const int span = _maximum - _minimum;
        const std::int64_t offset = _value - _minimum;
        if (_orientation == orientation_enum::HORIZONTAL) {
            const int track = std::max(0, groove.width() - handle);
            const int travel = span <= 0
                ? 0
                : static_cast<int>((static_cast<std::int64_t>(track) * offset + span / 2) / span);
            const int center_x = groove.x() + handle / 2 + travel;
            const int center_y = groove.y() + groove.height() / 2;
            return ::hwshqtb::gui::rect_t{ center_x - handle / 2, center_y - handle / 2, handle, handle };
        }
        const int track = std::max(0, groove.height() - handle);
        const int travel = span <= 0
            ? 0
            : static_cast<int>((static_cast<std::int64_t>(track) * offset + span / 2) / span);
        const int center_x = groove.x() + groove.width() / 2;
        const int center_y = groove.bottom() - handle / 2 - travel;
        return ::hwshqtb::gui::rect_t{ center_x - handle / 2, center_y - handle / 2, handle, handle };
    }

    int slider_t::value_from_position(::hwshqtb::gui::point_t local) const {
        const style_t& style = default_style();
        const ::hwshqtb::gui::rect_t groove = groove_rect();
        const int handle = style.pixel_metric(pixel_metric_enum::SLIDER_HANDLE_SIZE);
        const int span = _maximum - _minimum;
        if (span <= 0) {
            return _minimum; // an empty range has exactly one value
        }
        int track = 0;
        int offset = 0;
        if (_orientation == orientation_enum::HORIZONTAL) {
            const int begin = groove.x() + handle / 2;
            track = groove.width() - handle;
            if (track <= 0) {
                return _minimum; // no travel space: the handle cannot move
            }
            offset = std::clamp(local.x() - begin, 0, track);
        }
        else {
            const int bottom = groove.bottom() - handle / 2;
            track = groove.height() - handle;
            if (track <= 0) {
                return _minimum;
            }
            offset = std::clamp(bottom - local.y(), 0, track); // a vertical slider grows upwards
        }
        const std::int64_t mapped =
            (static_cast<std::int64_t>(span) * offset + track / 2) / track; // nearest value
        return _minimum + static_cast<int>(mapped);
    }

    void slider_t::device_event(::hwshqtb::gui::device_event_t* event) {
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
        if (pointer.pressed && inside) {
            _dragging = true;
            consumed = true;
            slider_pressed();
            set_value(value_from_position(pointer.position));
        }
        if (_dragging) {
            consumed = true; // keep the drag while it is held, even away from the groove
            const bool left_held = (pointer.buttons & ::hwshqtb::gui::mouse_button_flag::LEFT)
                != ::hwshqtb::gui::mouse_button_flag::NONE;
            if (left_held) {
                set_value(value_from_position(pointer.position));
            }
        }
        if (pointer.released && _dragging) {
            _dragging = false;
            consumed = true;
            set_value(value_from_position(pointer.position));
            slider_released();
        }
        if (detail::end_drag_step(step, pointer.pressed, pointer.released, pointer.pressed && consumed,
                                  _hovered, _dragging, _down)) {
            update(); // hover/press feedback lives in the pixels: repaint this control
        }
        if (consumed) {
            event->accept();
        }
    }

    void slider_t::input_event(::hwshqtb::gui::input_event_t* event) {
        const ::hwshqtb::gui::input_t& in = event->input();

        if (!enabled() || !focused()) {
            return;
        }

        int target = _value;
        if (!detail::keyboard_target(in.key, _value, _minimum, _maximum, _single_step, _page_step,
                                     true, target)) {
            return;
        }
        event->accept(); // the slider owns all of these keys, change or not
        if (in.key_pressed) {
            set_value(target);
        }
    }

    void slider_t::paint_event(paint_event_t* event) {
        ::hwshqtb::gui::painter_t& painter = event->painter();
        const style_t& style = default_style();
        control_state_t state;
        state.enabled = enabled();
        state.hovered = hovered();
        state.pressed = _down;
        state.focused = focused();
        style.draw_control(control_element_enum::SLIDER_GROOVE, painter, groove_rect(), state);
        const ::hwshqtb::gui::rect_t handle = handle_rect();
        if (!handle.isEmpty()) {
            style.draw_control(control_element_enum::SLIDER_HANDLE, painter, handle, state);
        }
    }

    META_OBJECT(slider_t);
    META_REGISTER_WIDGET(slider_t);
}
