#ifndef HWSHQTB__UI__PUSH_BUTTON_T_H
#define HWSHQTB__UI__PUSH_BUTTON_T_H

/// @file push_button_t.h
/// @brief push_button_t: a control of the ui layer (I1) — ONE control
///        implementation serves the retained tree and the immediate host.
///
/// @par Two hosts, one state machine
/// push_button_t knows nothing about a host. device_event() consumes a pointer press inside its
/// rectangle, keeps the press while the button is held, clicks on a release inside and cancels on a
/// release outside; input_event() turns a focused Space/Return press into the same click. paint_event()
/// draws it. The retained host calls these virtuals from its world; ui::im_host_t calls the same ones
/// from its frame handler. The "clicked" result leaves the control
/// through the USER property, which is what the immediate host's control() reads: an immediate-mode
/// caller writes
/// @code
/// if (ui.control("push_button_t", "ok").get<bool>()) { ... }
/// @endcode
/// and never sees a pointer.
///
/// @par clicked, not activated
/// activated is the ITEM VIEW / combo box vocabulary: select a row or an item and activate it. A
/// button's event is clicked: the control, its property, its getter and its signals all say clicked.
///
/// @par Construction
/// There are two constructors and they mean different things:
///  - push_button_t() is what the class registry's create() needs (meta_object_t::new_instance runs a
///    0-argument constructor). The object is a visual root until a host parents it;
///  - push_button_t(widget_t* parent) is the retained-tree form (the constructor parents the widget).
/// There is deliberately no `push_button_t(widget_t* parent = nullptr)` single form: a defaulted
/// parameter is still a REFLECTED parameter, so new_instance() would have to be given an argument,
/// and "create by name" would break.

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
    /// @brief A push button: background + one-pixel border + centred label, with hover/press feedback.
    ///
    /// @par The click state machine
    ///  - press inside (pointer_t::pressed with pointer_t::position inside rect()): remember the press,
    ///    consume the input;
    ///  - while pressed: keep consuming, so the input does not fall through to the retained tree;
    ///  - release inside: the button CLICKS for that one frame and emits clicked(true); consume;
    ///  - release outside: cancel, emit nothing, consume (the press was ours, so the release is too).
    /// A disabled button consumes nothing and can never click.
    ///
    /// @par Keyboard
    /// The button is an interactive control, so its focus policy is
    /// focus_policy_enum::STRONG_FOCUS by default (a press focuses it and Tab reaches it). While it
    /// holds the focus, a Space or Return press step counts as one complete press-and-release: the
    /// button clicks once (get_clicked() is true and clicked(true) fires) and consumes the
    /// step. A disabled button consumes nothing. Any other key, and every key step without the
    /// focus, returns false so the step falls through — Tab is never this control's business.
    ///
    /// @par The USER property
    /// clicked is the class's property_trait_flag::USER property: true only on the frame the button
    /// was clicked, false every other frame. That one bool is the whole value the immediate host's
    /// control() returns for a button; a host that has access to the object can read text as well.
    /// It is a COMMAND result and the property is READ-ONLY, so it is not state: there is nothing to
    /// write back, and the state store records no state for a button.
    ///
    /// @par Painting
    /// paint_event() asks default_style() for the button frame and for the text, so it names no colour
    /// and no pixel value; the painter is already translated to this widget and clipped to its
    /// rectangle by the framework's paint dispatch.
    class HWSHQTB_UI_EXPORT push_button_t: public widget_t {
        OBJECT

    public:
        /// @brief Construct a button with no visual parent (the class registry's creation path).
        /// @note The label starts as "Button". A host that creates the button through
        ///       object_t::create() parents it afterwards (object_t::create(..., parent)).
        push_button_t();

        /// @brief Construct a button inside a retained widget tree.
        /// @param parent The visual parent; nullptr makes this a root widget.
        explicit push_button_t(widget_t* parent);

        /// @brief The label.
        /// @note The `text` property; the writer is set_text() and the notifier text_changed().
        [[= ::hwshqtb::metaobject::make_property("text", "set_text", "text_changed")]]
        std::string_view text() const;

        /// @brief Replace the label and emit text_changed() when it actually changes.
        /// @param text The new label; it is copied.
        void set_text(std::string_view text);

        /// @brief Whether the button was clicked by the frame that drove this control.
        /// @return true only on the frame of the clicking release (or Space/Return); false afterwards.
        /// @note The class's USER property (property_trait_flag::USER): the immediate host's
        ///       control() returns exactly this value, and at most one property per class may carry the
        ///       trait (enforced at compile time by build_property_infos).
        /// @note The property is read-only: its value is a command result, not state, so the host's
        ///       state store never snapshots it. The notifier is the clicked event itself.
        [[= ::hwshqtb::metaobject::make_property("clicked", "", "clicked", "", ::hwshqtb::metaobject::property_trait_flag::USER)]]
        bool get_clicked() const;

        /// @brief The natural size derived from the label: text width plus two paddings on the
        ///        horizontal axis, the fixed button height on the vertical axis.
        /// @return {2 * padding + text.size() * font advance, fixed height}.
        /// @note This is the button's OPINION. A layout asks item2d_t::effective_size_hint(), which
        ///       lets set_fixed_size() win and clamps to the minimum, so the button never has to
        ///       know about constraints.
        ::hwshqtb::gui::extent_t size_hint() const override;

        /// @brief The smallest size the button accepts: its size_hint().
        /// @note Font derived, like the hint: the text is the content, so the layout must not squeeze the
        ///       button narrower than it (that is what made button captions overlap their neighbours).
        ::hwshqtb::gui::extent_t minimum_size_hint() const override;

        /// @brief Drive the pointer half of the click state machine (press, hold, release).
        /// @param event The pointer step; event->pointer().position is in this widget's coordinates.
        /// @note The accept bit answers whether the button owns the input: on the press, while held,
        ///       and on the release (whether it clicked or cancelled). A disabled button consumes
        ///       nothing.
        void device_event(::hwshqtb::gui::device_event_t* event) override;

        /// @brief Drive the keyboard half of the click state machine (Space/Return).
        /// @param event The input step; event->input() carries the key payload.
        /// @note The accept bit answers whether the button owns the input: on a Space/Return press
        ///       step while it holds the focus. A disabled button consumes nothing.
        void input_event(::hwshqtb::gui::input_event_t* event) override;

        /// @brief Emitted when set_text() actually changes the label.
        /// @param text The new label.
        SIGNAL(void text_changed(std::string_view text) const)

        /// @brief Emitted when the frame's clicked value changes: true on the click frame, false when
        ///        it clears.
        /// @param clicked The new value of the USER property; defaults to true, so a call without an
        ///        argument means "clicked".
        /// @note This one signal is both the click event and the notifier of the clicked USER
        ///       property. A click raises clicked(true); the following driven frame raises
        ///       clicked(false) when the frame value clears.
        SIGNAL(void clicked(bool clicked = true) const)

    protected:
        /// @brief Draw the button frame and the label through default_style().
        /// @param event The paint event; event.painter() is already translated to this widget and
        ///        clipped to rect().
        void paint_event(paint_event_t* event) override;

    private:
        /// @brief The label.
        std::string _text = "Button";
        /// @brief Whether the press this control consumed is still held (its own down appearance).
        /// @note The framework keeps no generic press state: press/release arrive as edges in the
        ///       device_event_t, and the control derives its pressed feedback from the step it
        ///       consumed.
        bool _down = false;
        /// @brief Whether the pointer was inside this button in the last device_event().
        bool _hovered = false;
        /// @brief Whether the button was clicked in the frame being driven.
        bool _clicked = false;
    };
}

#endif
