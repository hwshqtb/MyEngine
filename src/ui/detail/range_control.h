#ifndef HWSHQTB__UI__DETAIL__RANGE_CONTROL_H
#define HWSHQTB__UI__DETAIL__RANGE_CONTROL_H

/// @file range_control.h
/// @brief The shared value-range model, keyboard step and drag-step plumbing of the range controls
///        (slider, scroll bar, progress bar); internal, not installed.

#include "hwshqtb/gui/geometry.h"
#include "hwshqtb/ui/orientation.h"

namespace hwshqtb::ui::detail {
    /// @brief Install the range [minimum, maximum] (swapped when inverted) and clamp @p value into it.
    /// @return Whether the stored value changed.
    bool set_range(int& minimum, int& maximum, int& value, int new_minimum, int new_maximum);

    /// @brief Store @p new_value clamped into [minimum, maximum].
    /// @return Whether the stored value changed.
    bool set_value(int minimum, int maximum, int& value, int new_value);

    /// @brief Store a step; a negative step is stored as 0.
    void set_step(int& step, int new_step);

    /// @brief Store a new orientation.
    /// @return Whether it changed (a control repaints only on a real change).
    bool set_orientation(orientation_enum& current, orientation_enum next);

    /// @brief The extent of an orientation-aware bar: @p length along the travel axis, @p cross across.
    ::hwshqtb::gui::extent_t oriented_extent(orientation_enum orientation, int length, int cross);

    /// @brief The groove rectangle centred on the short axis of @p bounds, at most @p thickness thick.
    ::hwshqtb::gui::rect_t centred_groove_rect(::hwshqtb::gui::rect_t bounds, int thickness,
                                               orientation_enum orientation);

    /// @brief Map a value-navigation key onto the value it asks for.
    /// @param key The backend key code.
    /// @param value The current value.
    /// @param minimum The lower bound of the stored range.
    /// @param maximum The upper bound of the stored range.
    /// @param single_step The arrow-key step.
    /// @param page_step The Page Up / Page Down step.
    /// @param up_increases Whether Up/PageUp move toward the maximum (a vertical slider) instead of
    ///        toward the minimum (a scroll bar); the arrow keys outside that pair always follow the
    ///        horizontal convention (Left decreases, Right increases).
    /// @param target Receives the requested value when the key is handled.
    /// @return Whether the key is a value-navigation key the control owns.
    bool keyboard_target(int key, int value, int minimum, int maximum, int single_step, int page_step,
                         bool up_increases, int& target);

    /// @brief A drag control's presentation state captured at the start of one pointer step.
    struct drag_step_t {
        /// @brief The hover state before the step.
        bool was_hovered = false;
        /// @brief The drag state before the step.
        bool was_dragging = false;
        /// @brief The pressed appearance before the step.
        bool was_down = false;
        /// @brief Whether the control is disabled, so the step ends right after it started.
        bool disabled = false;
    };

    /// @brief Start a pointer step: capture the previous state, track the hover state and drop a
    ///        press when the control is disabled.
    /// @param enabled Whether the control takes input.
    /// @param inside Whether the pointer is inside the control's rectangle.
    /// @param hovered The hover state; written.
    /// @param dragging The drag state; cleared when disabled.
    /// @param down The pressed appearance; cleared when disabled.
    /// @return The captured previous state; disabled means the caller stops here.
    drag_step_t begin_drag_step(bool enabled, bool inside, bool& hovered, bool& dragging, bool& down);

    /// @brief Finish a pointer step: maintain the pressed appearance and answer whether to repaint.
    /// @param step The state begin_drag_step() captured.
    /// @param pressed Whether the step carries the press edge.
    /// @param released Whether the step carries the release edge.
    /// @param press_consumed Whether the control consumed this step's press.
    /// @param hovered The hover state.
    /// @param dragging The drag state.
    /// @param down The pressed appearance; written.
    /// @return Whether the hover, drag or pressed state changed, so the control has to be repainted.
    bool end_drag_step(const drag_step_t& step, bool pressed, bool released, bool press_consumed,
                       bool hovered, bool dragging, bool& down);
}

#endif
