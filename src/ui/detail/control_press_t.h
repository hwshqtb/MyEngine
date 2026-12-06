#ifndef HWSHQTB__UI__DETAIL__CONTROL_PRESS_T_H
#define HWSHQTB__UI__DETAIL__CONTROL_PRESS_T_H

/// @file control_press_t.h
/// @brief The hover/press/release state machine shared by the click controls (internal, not installed).

namespace hwshqtb::ui::detail {
    /// @brief The outcome of driving one pointer step through a click control.
    struct control_press_t {
        /// @brief The control owns this step: it was pressed, is held, or the release follows its press.
        bool consumed = false;
        /// @brief A press this control held was released inside it, so the control activates.
        bool activated = false;
        /// @brief The hover or pressed state changed and the control's appearance has to be repainted.
        bool repaint = false;
    };

    /// @brief Drive the shared press/hold/release state machine of a click control.
    ///
    /// A press inside the control is remembered and consumed; every step while it is held is
    /// consumed so the input does not fall through; a release inside activates the control and a
    /// release outside cancels without activating. A disabled control consumes nothing and never
    /// holds a press.
    ///
    /// @param enabled Whether the control takes input.
    /// @param inside Whether the pointer position is inside the control's rectangle.
    /// @param pressed Whether this step carries the press edge.
    /// @param released Whether this step carries the release edge.
    /// @param hovered The control's hover state; written.
    /// @param down The control's pressed state; written.
    /// @return The step's outcome.
    inline control_press_t track_control_press(bool enabled, bool inside,
                                               bool pressed, bool released,
                                               bool& hovered, bool& down) noexcept {
        const bool was_hovered = hovered;
        const bool was_down = down;
        hovered = inside;

        if (!enabled) {
            down = false;
            return { false, false, hovered != was_hovered || down != was_down };
        }

        bool consumed = false;
        if (pressed && inside) {
            down = true;
            consumed = true;
        }
        if (down) {
            consumed = true; // keep the capture while held
        }
        bool activated = false;
        if (released && down) {
            down = false;
            consumed = true;
            activated = inside;
        }
        return { consumed, activated, hovered != was_hovered || down != was_down };
    }
}

#endif
