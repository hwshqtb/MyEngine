#ifndef HWSHQTB__UI__CHECK_BOX_T_H
#define HWSHQTB__UI__CHECK_BOX_T_H

/// @file check_box_t.h
/// @brief check_box_t: a check box with a style-drawn indicator and a one-line label (the QCheckBox
///        subset of the ui layer).

#include <string>
#include <string_view>

#include "hwshqtb/gui/interaction_t.h"
#include "hwshqtb/metaobject/macros.h"
#include "hwshqtb/ui/export.h"
#include "hwshqtb/ui/widget_t.h"

namespace hwshqtb::gui {
    class painter_t;
}

namespace hwshqtb::ui {
    /// @brief A check box: an indicator plus a one-line label, toggled by a click or by Space.
    ///
    /// @par Persistent state and the USER property
    /// checked is PERSISTENT state and has a setter (set_checked()), so a caller may keep the value
    /// itself and write it back every frame. It is also the class's property_trait_flag::USER
    /// property: the immediate host's control() returns the checked value, and because the property
    /// is writable the host snapshots and restores it across passes. checked_changed(bool)
    /// announces every real change, whatever its origin (a click, Space or set_checked()); there is
    /// no separate event channel.
    ///
    /// @par The toggle state machine
    /// The check box is an interactive control, so its focus policy is focus_policy_enum::STRONG_FOCUS
    /// by default (a press focuses it and Tab reaches it).
    ///  - press inside (pointer_t::pressed with pointer_t::position inside rect()): remember the
    ///    press, consume;
    ///  - while pressed: keep consuming, so the input does not fall through to the retained tree;
    ///  - release inside: flip checked through set_checked() (one checked_changed), consume;
    ///  - release outside: cancel the press, flip nothing, consume (the press was ours);
    ///  - Space press while the control holds the focus: flip exactly like a release inside; the
    ///    release edge of Space is consumed too, and every other key falls through;
    ///  - disabled: consume nothing and never flip.
    ///
    /// @par Painting and size
    /// paint_event() draws the indicator and the text through default_style(), which also provides
    /// the indicator size, the spacing, the padding and the row height the size hint uses. The control
    /// names no colour and no pixel value.
    class HWSHQTB_UI_EXPORT check_box_t: public widget_t {
        OBJECT

    public:
        /// @brief Construct a check box with no visual parent (the class registry's creation path).
        /// @note The text starts empty and the box is unchecked.
        check_box_t();

        /// @brief Construct a check box inside a retained widget tree.
        /// @param parent The visual parent; nullptr makes this a root widget.
        explicit check_box_t(widget_t* parent);

        /// @brief The label.
        /// @note The `text` property; the writer is set_text() and the notifier text_changed().
        [[= ::hwshqtb::metaobject::make_property("text", "set_text", "text_changed")]]
        std::string_view text() const;

        /// @brief Replace the label and emit text_changed() when it actually changes.
        /// @param text The new label; it is copied.
        void set_text(std::string_view text);

        /// @brief Whether the check box is checked.
        /// @note The `checked` property; the writer is set_checked() and the notifier is
        ///       checked_changed(). It carries the USER trait: the immediate host's control() returns
        ///       this value, and a writable USER property is what the host snapshots across passes.
        [[= ::hwshqtb::metaobject::make_property("checked", "set_checked", "checked_changed", "", ::hwshqtb::metaobject::property_trait_flag::USER)]]
        bool checked() const;

        /// @brief Set the checked state.
        /// @param checked The new state; this is the setter the external-value model drives.
        /// @note Emits checked_changed(checked) when the value actually changes (a state
        ///       notification, whatever its origin).
        void set_checked(bool checked);

        /// @brief The natural size: the indicator, the spacing and the text, plus the style's padding.
        /// @return {2 * TEXT_PADDING + INDICATOR_SIZE + INDICATOR_SPACING + text width,
        ///          max(LINE_HEIGHT, text height + 2 * TEXT_VERTICAL_PADDING)}.
        ::hwshqtb::gui::extent_t size_hint() const override;

        /// @brief The smallest size the check box accepts: its size_hint().
        /// @note Font derived, like the hint: the indicator plus the text is the content, so shrinking the
        ///       box below it overlaps the caption.
        ::hwshqtb::gui::extent_t minimum_size_hint() const override;

        /// @brief Drive the pointer half of the toggle state machine (press and release).
        /// @param event The pointer step; event->pointer().position is in this control's coordinates.
        /// @note The accept bit answers whether the control owns the input: on the press, while held,
        ///       and on the release. A disabled control consumes nothing.
        void device_event(::hwshqtb::gui::device_event_t* event) override;

        /// @brief Drive the keyboard half of the toggle state machine (Space).
        /// @param event The input step; event->input() carries the key payload.
        /// @note The accept bit answers whether the control owns the input: on a Space press or
        ///       release step while it holds the focus. A disabled control consumes nothing.
        void input_event(::hwshqtb::gui::input_event_t* event) override;

        /// @brief Emitted when set_text() actually changes the label.
        /// @param text The new label.
        SIGNAL(void text_changed(std::string_view text) const)

        /// @brief Emitted when the checked state actually changes.
        /// @param checked The new checked state.
        SIGNAL(void checked_changed(bool checked) const)

    protected:
        /// @brief Draw the indicator and the label through default_style().
        /// @param event The paint event; event.painter() is already translated to this widget and
        ///        clipped to rect().
        void paint_event(paint_event_t* event) override;

    private:
        /// @brief The label.
        std::string _text;
        /// @brief The persistent checked state (set_checked() writes it; a release or Space flips it).
        bool _checked = false;
        /// @brief Whether the pointer was inside this control in the last device_event().
        bool _hovered = false;
        /// @brief The press this control consumed is still held (its own down appearance).
        /// @note The framework keeps no generic press state: press/release arrive as edges in the
        ///       device_event_t, and the control derives its pressed feedback from the step it
        ///       consumed.
        bool _down = false;
    };
}

#endif
