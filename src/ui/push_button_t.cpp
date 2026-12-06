/// @file push_button_t.cpp
/// @brief push_button_t: the click/keyboard state machine and the painting through default_style().

#include "hwshqtb/ui/push_button_t.h"

#include "detail/control_press_t.h"

#include "hwshqtb/gui/font_t.h"
#include "hwshqtb/gui/painter_t.h"
#include "hwshqtb/metaobject/register_object.h"
#include "hwshqtb/ui/style_t.h"

namespace hwshqtb::ui {
    push_button_t::push_button_t():
        widget_t(nullptr) {
        set_focus_policy(focus_policy_enum::STRONG_FOCUS);
        set_opaque(true); // the frame fills rect() with an opaque colour before the border and label
    }

    push_button_t::push_button_t(widget_t* parent):
        widget_t(parent) {
        set_focus_policy(focus_policy_enum::STRONG_FOCUS);
        set_opaque(true);
    }

    void push_button_t::set_text(std::string_view text) {
        if (_text == text) {
            return;
        }
        _text.assign(text);
        update(); // the label is drawn content: the frame has to repaint it
        text_changed(_text);
    }

    std::string_view push_button_t::text() const {
        return _text;
    }

    ::hwshqtb::gui::extent_t push_button_t::size_hint() const {
        const ::hwshqtb::gui::font_metrics_t metrics{};
        const style_t& style = default_style();
        // The RESOLVED face's extent, not "bytes x one cell": with a proportional face a character is
        // not one cell wide, and a wide character is not its UTF-8 length.
        const int text_width = metrics.text_extent(_text).width();
        return ::hwshqtb::gui::extent_t{
            text_width + 2 * style.pixel_metric(pixel_metric_enum::TEXT_PADDING),
            style.pixel_metric(pixel_metric_enum::BUTTON_HEIGHT) };
    }

    /// @brief The button refuses to be narrower than its text.
    /// @return size_hint().
    /// @note The text is the content, so letting a layout compress the button below it makes the
    ///       labels overlap; Qt's QPushButton::minimumSizeHint() answers sizeHint() for the same
    ///       reason. The floor is font derived because the hint is.
    ::hwshqtb::gui::extent_t push_button_t::minimum_size_hint() const {
        return size_hint();
    }

    bool push_button_t::get_clicked() const {
        return _clicked;
    }

    void push_button_t::device_event(::hwshqtb::gui::device_event_t* event) {
        const ::hwshqtb::gui::pointer_t& pointer = event->pointer();
        const bool was_clicked = _clicked;
        // clicked is a PER-FRAME result: it is cleared by the next frame that drives the control.
        _clicked = false;
        const detail::control_press_t press = detail::track_control_press(
            enabled(), rect().contains(pointer.position), pointer.pressed, pointer.released,
            _hovered, _down);
        _clicked = press.activated;

        if (press.repaint) {
            update(); // hover/press feedback lives in the pixels: repaint this control
        }
        if (_clicked != was_clicked) {
            clicked(_clicked);
        }
        if (press.consumed) {
            event->accept();
        }
    }

    void push_button_t::input_event(::hwshqtb::gui::input_event_t* event) {
        const ::hwshqtb::gui::input_t& in = event->input();
        const bool was_clicked = _clicked;
        // clicked is a PER-FRAME result: it is cleared by the next frame that drives the control.
        _clicked = false;

        if (!enabled()) {
            if (was_clicked) {
                clicked(false);
            }
            return;
        }

        bool consumed = false;
        if (in.key != 0) {
            // The button owns Space and Return while it holds the focus and consumes both edges of
            // them; every other key falls through.
            if (focused() && (in.key == ::hwshqtb::gui::interaction_t::space_key
                              || in.key == ::hwshqtb::gui::interaction_t::return_key)) {
                consumed = true;
                if (in.key_pressed) {
                    // One key press is one complete press-and-release: click exactly once.
                    _clicked = true;
                }
            }
        }

        if (_clicked != was_clicked) {
            clicked(_clicked);
        }
        if (consumed) {
            event->accept();
        }
    }

    void push_button_t::paint_event(paint_event_t* event) {
        ::hwshqtb::gui::painter_t& painter = event->painter();
        const style_t& style = default_style();
        const ::hwshqtb::gui::rect_t bounds = rect();
        control_state_t state;
        state.enabled = enabled();
        state.hovered = hovered();
        state.pressed = _down;
        state.focused = focused();
        state.text = _text;
        style.draw_control(control_element_enum::BUTTON_FRAME, painter, bounds, state);
        style.draw_control(control_element_enum::TEXT, painter, bounds, state);
    }

    META_OBJECT(push_button_t);
    META_REGISTER_WIDGET(push_button_t);
}
