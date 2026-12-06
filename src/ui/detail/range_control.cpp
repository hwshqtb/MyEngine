/// @file range_control.cpp
/// @brief The shared implementation behind the range controls (see range_control.h).

#include "range_control.h"

#include <algorithm>
#include <utility>

#include "hwshqtb/gui/interaction_t.h"

namespace hwshqtb::ui::detail {
    bool set_range(int& minimum, int& maximum, int& value, int new_minimum, int new_maximum) {
        if (new_maximum < new_minimum) {
            std::swap(new_minimum, new_maximum);
        }
        minimum = new_minimum;
        maximum = new_maximum;
        const int clamped = std::clamp(value, minimum, maximum);
        if (clamped == value) {
            return false;
        }
        value = clamped;
        return true;
    }

    bool set_value(int minimum, int maximum, int& value, int new_value) {
        const int clamped = std::clamp(new_value, minimum, maximum);
        if (clamped == value) {
            return false;
        }
        value = clamped;
        return true;
    }

    void set_step(int& step, int new_step) {
        step = std::max(0, new_step);
    }

    bool set_orientation(orientation_enum& current, orientation_enum next) {
        if (current == next) {
            return false;
        }
        current = next;
        return true;
    }

    ::hwshqtb::gui::extent_t oriented_extent(orientation_enum orientation, int length, int cross) {
        return orientation == orientation_enum::HORIZONTAL
            ? ::hwshqtb::gui::extent_t{ length, cross }
            : ::hwshqtb::gui::extent_t{ cross, length };
    }

    ::hwshqtb::gui::rect_t centred_groove_rect(::hwshqtb::gui::rect_t bounds, int thickness,
                                               orientation_enum orientation) {
        if (orientation == orientation_enum::HORIZONTAL) {
            const int height = std::min(bounds.height(), thickness);
            return ::hwshqtb::gui::rect_t{ bounds.x(), bounds.y() + (bounds.height() - height) / 2,
                                           bounds.width(), height };
        }
        const int width = std::min(bounds.width(), thickness);
        return ::hwshqtb::gui::rect_t{ bounds.x() + (bounds.width() - width) / 2, bounds.y(), width,
                                       bounds.height() };
    }

    bool keyboard_target(int key, int value, int minimum, int maximum, int single_step, int page_step,
                         bool up_increases, int& target) {
        const int increase_key = up_increases ? ::hwshqtb::gui::interaction_t::up_key
                                              : ::hwshqtb::gui::interaction_t::down_key;
        const int decrease_key = up_increases ? ::hwshqtb::gui::interaction_t::down_key
                                              : ::hwshqtb::gui::interaction_t::up_key;
        const int page_increase_key = up_increases ? ::hwshqtb::gui::interaction_t::page_up_key
                                                   : ::hwshqtb::gui::interaction_t::page_down_key;
        const int page_decrease_key = up_increases ? ::hwshqtb::gui::interaction_t::page_down_key
                                                   : ::hwshqtb::gui::interaction_t::page_up_key;
        target = value;
        if (key == ::hwshqtb::gui::interaction_t::left_key || key == decrease_key) {
            target -= single_step;
        }
        else if (key == ::hwshqtb::gui::interaction_t::right_key || key == increase_key) {
            target += single_step;
        }
        else if (key == page_decrease_key) {
            target -= page_step;
        }
        else if (key == page_increase_key) {
            target += page_step;
        }
        else if (key == ::hwshqtb::gui::interaction_t::home_key) {
            target = minimum;
        }
        else if (key == ::hwshqtb::gui::interaction_t::end_key) {
            target = maximum;
        }
        else {
            return false;
        }
        return true;
    }

    drag_step_t begin_drag_step(bool enabled, bool inside, bool& hovered, bool& dragging, bool& down) {
        const drag_step_t step{ hovered, dragging, down, !enabled };
        hovered = inside;
        if (!enabled) {
            dragging = false;
            down = false;
        }
        return step;
    }

    bool end_drag_step(const drag_step_t& step, bool pressed, bool released, bool press_consumed,
                       bool hovered, bool dragging, bool& down) {
        // The down appearance is the control's own: a press it consumed shows the pressed look until
        // the release arrives, whether it began a drag or only acted once.
        if (pressed && press_consumed) {
            down = true;
        }
        if (released) {
            down = false;
        }
        return hovered != step.was_hovered || dragging != step.was_dragging || down != step.was_down;
    }
}
