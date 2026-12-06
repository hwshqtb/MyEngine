#ifndef HWSHQTB__UI__RADIO_BUTTON_T_H
#define HWSHQTB__UI__RADIO_BUTTON_T_H

/// @file radio_button_t.h
/// @brief radio_button_t: a radio button with the two-level exclusivity of Qt (same-parent automatic
///        exclusivity plus the explicit radio_group_t from radio_group_t.h).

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
    class radio_group_t;

    /// @brief A radio button: an indicator plus a one-line label, selecting itself on a click, on
    ///        Space and by the arrow keys among its automatic siblings.
    ///
    /// @par Two levels of exclusivity
    ///  1. Automatic (Qt's autoExclusive, on by default): the radio buttons sharing one object parent
    ///     are mutually exclusive. Selecting one clears every sibling that is also automatic (its own
    ///     auto_exclusive() is true and it belongs to no group) and each cleared sibling emits
    ///     checked_changed(false) — the state is never changed silently. set_auto_exclusive(false)
    ///     opts a button out.
    ///  2. Explicit (radio_group_t): a group ties buttons that may live under DIFFERENT parents
    ///     together. A button in a group is constrained by the group only and takes no part in the
    ///     same-parent automatic exclusivity, so the explicit group always wins.
    ///
    /// @par Persistent state and the USER property
    /// checked is PERSISTENT state and has a setter (set_checked()); it is also the class's
    /// property_trait_flag::USER property, so the immediate host's control() returns the checked
    /// value and the host snapshots and restores it across passes (the property is writable).
    /// checked_changed(bool) announces every real change, whatever its origin: a click, Space, an
    /// arrow-key move, a peer clearing this button or set_checked().
    ///
    /// @par Selection rules
    ///  - a click inside (press and release) selects the button; clicking an ALREADY selected button
    ///    keeps it selected and emits nothing (Qt);
    ///  - Space with the focus selects it;
    ///  - Left/Up/Right/Down with the focus move the selection and the focus to the previous/next
    ///    automatic sibling (wrapping, child order); a button inside an explicit group has no
    ///    automatic siblings, so there the arrows fall through;
    ///  - set_checked(true) makes the button checked and clears its exclusive peers, and announces
    ///    the button's own change through checked_changed(true);
    ///  - a disabled button consumes nothing and never changes.
    ///
    /// @par Painting and size
    /// paint_event() draws the indicator and the text through default_style(), which also provides the
    /// indicator size, the spacing, the padding and the row height the size hint uses.
    class HWSHQTB_UI_EXPORT radio_button_t: public widget_t {
        OBJECT

    public:
        /// @brief Construct a radio button with no visual parent (the class registry's creation path).
        /// @note The text starts empty, the button is unchecked, automatic exclusivity is on and the
        ///       focus policy is focus_policy_enum::STRONG_FOCUS.
        radio_button_t();

        /// @brief Construct a radio button inside a retained widget tree.
        /// @param parent The visual parent; nullptr makes this a root widget.
        /// @note The focus policy is focus_policy_enum::STRONG_FOCUS (an interactive control).
        explicit radio_button_t(widget_t* parent);

        /// @brief Detach from the explicit group; a group must never keep a pointer to a dead button.
        ~radio_button_t() override;

        /// @brief The label.
        /// @note The `text` property; the writer is set_text() and the notifier text_changed().
        [[= ::hwshqtb::metaobject::make_property("text", "set_text", "text_changed")]]
        std::string_view text() const;

        /// @brief Replace the label and emit text_changed() when it actually changes.
        /// @param text The new label; it is copied.
        void set_text(std::string_view text);

        /// @brief Whether the button is checked.
        /// @note The `checked` property; the writer is set_checked() and the notifier is
        ///       checked_changed(). It carries the USER trait: the immediate host's control() returns
        ///       this value, and a writable USER property is what the host snapshots across passes.
        /// @note Restoring writes through set_checked(), so an ON value also clears the exclusive
        ///       peers, exactly like any other checked write.
        [[= ::hwshqtb::metaobject::make_property("checked", "set_checked", "checked_changed", "", ::hwshqtb::metaobject::property_trait_flag::USER)]]
        bool checked() const;

        /// @brief Set the checked state and clear the exclusive peers when it turns on.
        /// @param checked The new state.
        /// @note Turning the button ON clears the peers it is exclusive with (each emits
        ///       checked_changed(false)).
        /// @note Emits checked_changed(checked) for this button when the value actually changes (a
        ///       state notification, whatever its origin). Turning it OFF clears only this button (a
        ///       group may then have no checked member).
        void set_checked(bool checked);

        /// @brief Whether the same-parent automatic exclusivity is on (the default).
        bool is_auto_exclusive() const;

        /// @brief Enable or disable the same-parent automatic exclusivity.
        /// @param auto_exclusive The new flag (on by default).
        /// @note It has no effect while the button belongs to a radio_group_t: the group wins.
        void set_auto_exclusive(bool auto_exclusive);

        /// @brief The explicit group this button belongs to, or nullptr.
        radio_group_t* group() const;

        /// @brief The natural size: the indicator, the spacing and the text, plus the style's padding.
        /// @return {2 * TEXT_PADDING + INDICATOR_SIZE + INDICATOR_SPACING + text width,
        ///          max(LINE_HEIGHT, text height + 2 * TEXT_VERTICAL_PADDING)}.
        ::hwshqtb::gui::extent_t size_hint() const override;

        /// @brief The smallest size the radio button accepts: its size_hint().
        /// @note Font derived, like the hint: the indicator plus the text is the content, so shrinking it
        ///       below that overlaps the caption.
        ::hwshqtb::gui::extent_t minimum_size_hint() const override;

        /// @brief Drive the pointer half of the selection state machine (press and release).
        /// @param event The pointer step; event->pointer().position is in this control's coordinates.
        /// @note The accept bit answers whether the control owns the input: on the press, while held,
        ///       and on the release. A disabled control consumes nothing.
        void device_event(::hwshqtb::gui::device_event_t* event) override;

        /// @brief Drive the keyboard half of the selection state machine (Space and the arrows).
        /// @param event The input step; event->input() carries the key payload.
        /// @note The accept bit answers whether the control owns the input: on a Space press, and on
        ///       an arrow press while it has an automatic group. A disabled control consumes nothing.
        void input_event(::hwshqtb::gui::input_event_t* event) override;

        /// @brief Emitted when set_text() actually changes the label.
        /// @param text The new label.
        SIGNAL(void text_changed(std::string_view text) const)

        /// @brief Emitted when the checked state changes (by this button or by a peer clearing it).
        /// @param checked The new checked state.
        SIGNAL(void checked_changed(bool checked) const)

    protected:
        /// @brief Draw the indicator and the label through default_style().
        /// @param event The paint event; event.painter() is already translated to this widget and
        ///        clipped to rect().
        void paint_event(paint_event_t* event) override;

    private:
        /// @brief Clear the button because an exclusive peer was selected; emits checked_changed(false).
        void uncheck_from_peer();

        /// @brief Clear the exclusive peers of a button that just became checked.
        void uncheck_exclusive_peers();

        /// @brief The automatic sibling to move the selection to, or nullptr when this button has no
        ///        automatic set (it is in a group or auto_exclusive() is off).
        radio_button_t* automatic_sibling(bool backwards) const;

        /// @brief The group this button belongs to, or nullptr (the group writes it on add/remove).
        radio_group_t* _group = nullptr;
        /// @brief The label.
        std::string _text;
        /// @brief The persistent checked state.
        bool _checked = false;
        /// @brief Whether the pointer was inside this control in the last device_event().
        bool _hovered = false;
        /// @brief The press this control consumed is still held (its own down appearance).
        /// @note The framework keeps no generic press state: press/release arrive as edges in the
        ///       device_event_t, and the control derives its pressed feedback from the step it
        ///       consumed.
        bool _down = false;
        /// @brief Whether same-parent automatic exclusivity applies (on by default).
        bool _auto_exclusive = true;

        /// @brief The group manages membership (and may read/write the state it enforces).
        friend class radio_group_t;
    };
}

#endif
