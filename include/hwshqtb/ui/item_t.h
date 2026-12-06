#ifndef HWSHQTB__UI__ITEM_T_H
#define HWSHQTB__UI__ITEM_T_H

/// @file item_t.h
/// @brief item_t: a node of the item tree — the item-level state (visibility and enablement), the
///        paint, hit and interaction entries, and the host request channel.

#include <cstddef>
#include <limits>

#include "hwshqtb/gui/geometry.h"
#include "hwshqtb/gui/interaction_t.h"
#include "hwshqtb/gui/ray_t.h"
#include "hwshqtb/gui/region_t.h"
#include "hwshqtb/metaobject/flag_t.h"
#include "hwshqtb/metaobject/object_t.h"
#include "hwshqtb/ui/export.h"
#include "hwshqtb/ui/ui_event_t.h"

namespace hwshqtb::gui {
    class painter_t;
}

namespace hwshqtb::ui {
    class world_t;

    /// @brief How an item can receive keyboard focus (the QWidget::FocusPolicy subset W3 needs).
    ///
    /// @par The minimal model
    ///  - no_focus: never focusable; neither a click nor Tab reaches it;
    ///  - click_focus: a press inside focuses it (and it is focusable, so Tab reaches it too);
    ///  - tab_focus: Tab reaches it, but a press does not move focus to it;
    ///  - strong_focus: both a press and Tab focus it.
    ///
    /// is_focusable() is "visible (in the window), enabled and not no_focus" — that is the definition
    /// the Tab chain uses, so in this minimal model click_focus is also tab-reachable (Qt's ClickFocus
    /// is not; W3 deliberately keeps the four policies but only two behaviours on that axis). Only
    /// click_focus / strong_focus state an intent to move focus on a press. The default is no_focus,
    /// so nothing becomes focusable by accident.
    enum struct focus_policy_enum {
        /// @brief Never focusable (the default).
        NO_FOCUS,
        /// @brief Focused by a press inside; also reachable by Tab under is_focusable().
        CLICK_FOCUS,
        /// @brief Reachable by Tab only; a press does not focus it.
        TAB_FOCUS,
        /// @brief Focused by a press inside and reachable by Tab.
        STRONG_FOCUS,
    };

    /// @brief Where an item sits in its parent's coordinate system (the base of the per-dimension
    ///        placements).
    ///
    /// @par Why a base class
    /// The placement is dimension specific — an axis-aligned rectangle for the 2D layer, a matrix
    /// for the 3D one — while "an item has a placement" is common. item_t therefore declares the
    /// accessor returning this base, and a dimension subclass narrows the return type (C++
    /// covariant return types work on references, so the narrowing costs nothing).
    ///
    /// @par The default instance
    /// An item that is not placed by anything — an item that contributes no coordinates of its own —
    /// answers one shared default instance, so it never has to invent coordinates and item_t stays
    /// concrete enough for such a subclass to derive from it.
    class HWSHQTB_UI_EXPORT item_placement_t {
    public:
        item_placement_t() = default;
        virtual ~item_placement_t() = default;
        item_placement_t(const item_placement_t&) = delete;
        item_placement_t& operator=(const item_placement_t&) = delete;
    };

    /// @brief A node that takes part in layout, painting and hit testing: the base of every visual
    ///        element of the ui layer.
    ///
    /// @par What an item is
    /// An item is an object_t with the operations a visual tree needs: paint itself, answer a hit and
    /// interact. Layout, painting and hit testing traverse the item tree only, so a plain object_t
    /// child (a controller, a model, a timer) is invisible to all three. The Tab chain is a chain of
    /// focusable ITEMS: a widget and an immediate host are peers there, because the session focus is
    /// an input-session fact, not a widget one. The VISUAL copy of that focus (the focus ring a
    /// widget paints) and the hover presentation state are widget state — see widget_t. Press and
    /// pointer ownership are deliberately NOT item state: every press and release edge already
    /// travels in the device_event_t of the step that carries it, and the session that delivers the
    /// step keeps the one delivery cursor it needs.
    ///
    /// @par Not everything is a widget
    /// The hierarchy is item_t -> { item2d_t, item3d_t } and, under item2d_t,
    /// { widget_t, im_host_t }: item2d_t adds the rectangle placement, the size negotiation and the
    /// 2D hit testing; widget_t adds the layout, the repaint sink and the frame orchestration; a
    /// host is a leaf. A ui::world_t is NOT an item: it is a plain object_t container that owns the
    /// top-level items, so the parent chain of a top-level item ends at the world without it being a
    /// node. The core layer knows none of them — is_item() is the marker every traversal asks for, in
    /// exactly the shape of is_widget(), which is narrowed to "is a ui::widget_t" and is used for
    /// type checks only (parent_widget()); is_item2d() narrows the traversal to the rectangular
    /// dimension in the same shape.
    ///
    /// @par Coordinates and painting
    /// An item's coordinates are its own: hit() and paint_event() work in them. map_to_global() /
    /// map_from_global() translate beyond them; item_t itself is not placed, so its default mapping
    /// returns the point unchanged and a 2D item (item2d_t) adds the parent chain of rectangle
    /// origins. paint_event() is NON-const on purpose: painting may update a cache. Its event carries
    /// a painter already translated to this item's origin and clipped to its rect().
    ///
    /// @par State versus extension points
    /// The two things every item HAS — the visibility flag and the enabled flag — are state of this
    /// class. Their accessors are not virtual. What an item DOES is where a subclass steps in: paint_event(),
    /// hit(), the input hooks (device_event() / input_event()) and the event handlers
    /// (paint_event(), focused_event(), visible_event(),
    /// enabled_event()) are virtual with a defined default, so a subclass overrides exactly the
    /// behaviour it has and inherits the rest. There is deliberately no pure virtual function: the
    /// base is not instantiable (its constructor is protected), which is how an abstract item is
    /// expressed here.
    ///
    /// @par Focus: state versus reaction
    /// The focus authority is the ui::world_t the item belongs to (item_t::world()); it dispatches a
    /// focused_event_t to report a move. This class keeps the virtual hook and NO focus flag, because
    /// a focus station need not be a widget: ui::im_host_t is an item2d_t that only reacts to the
    /// event (losing the outer focus clears its inner one). The
    /// VISUAL copy of the focus — the ring a control paints — lives on ui::widget_t.
    ///
    /// @par State changes are events
    /// Every real state change goes through event(): a setter constructs the matching ui_event_t on
    /// the stack, dispatches it with core_application::send_event() and the receiver's event() calls
    /// the matching handler. There is no deferred step and no queue: the handler runs inside the
    /// setter's call, exactly like the world and every host rely on.
    class HWSHQTB_UI_EXPORT item_t : public ::hwshqtb::metaobject::object_t {
        OBJECT

    public:
        ~item_t() override = default;

        /// @brief Whether the item is visible (its own flag, not its ancestors').
        /// @note The `visible` property: written by set_visible(), announced by visible_changed().
        /// @note NON-virtual: the flag is item state. Ancestors do not take part —
        ///       is_visible_in_window() is the question that walks the chain.
        /// @note noexcept.
        [[= ::hwshqtb::metaobject::make_property("visible", "set_visible", "visible_changed")]]
        bool visible() const noexcept;

        /// @brief Show or hide the item: record the state, dispatch the event, emit the signal and
        ///        request a repaint.
        /// @param visible The new visibility; an item that already holds the value is left alone.
        /// @note The event (visible_event_t -> visible_event()) is this item's OWN
        ///       reaction — widget_t asks its host for a frame there — while the signal tells the
        ///       observers. Both fire only on a real change.
        /// @note Order: state, event, signal, then the repaint request (notify_repaint()). An observer
        ///       therefore sees the new value through visible() and receives every reaction of the item
        ///       that owns the state. The request runs AFTER the handler: an override that reacts to
        ///       the state must not ask for a frame itself, because that request would be made before
        ///       the damage of this change is recorded (widget_t::notify_repaint() records it).
        /// @note NON-virtual: the state and its two notifications are one operation; a subclass
        ///       reacts by overriding visible_event(), never by hiding this setter.
        void set_visible(bool visible);

        /// @brief Whether the item is enabled (its own flag).
        /// @note The `enabled` property: written by set_enabled(), announced by enabled_changed().
        /// @note NON-virtual, like visible().
        /// @note noexcept.
        [[= ::hwshqtb::metaobject::make_property("enabled", "set_enabled", "enabled_changed")]]
        bool enabled() const noexcept;

        /// @brief Enable or disable the item: record the state, dispatch the event, emit the signal and
        ///        request a repaint.
        /// @param enabled The new enabled state; an item that already holds the value is left alone.
        /// @note The same order and the same split as set_visible(): event for the item itself, signal
        ///       for the observers, both only on a real change.
        void set_enabled(bool enabled);

        /// @brief Whether this item and every item ancestor are visible.
        /// @note The walk follows the ITEM parent chain, so a host's visibility also hides the
        ///       controls inside it; the first non-item object stops the walk (it has no visual flag).
        bool is_visible_in_window() const;

        /// @name Keyboard focus
        ///
        /// Focus is a SESSION fact, not item state: the world's Tab chain is a chain of focusable
        /// items, and an immediate host is a focus station exactly like a widget, so the chain lives
        /// on the item layer. The ui::world_t at the top of the parent chain is the authority; an item
        /// only ASKS through set_focused(). Without a world the call is a documented no-op — there is
        /// nobody to hold the focus.
        ///
        /// The authority reports a move by dispatching a focused_event_t; this layer keeps only the
        /// virtual hook (a station that is not a widget reacts there). ui::widget_t keeps the VISUAL
        /// copy of the focus for its own painting.
        /// @{
        /// @brief The focus policy (no_focus by default).
        /// @note The `focus_policy` property: written by set_focus_policy(), announced by
        ///       focus_policy_changed().
        [[= ::hwshqtb::metaobject::make_property("focus_policy", "set_focus_policy", "focus_policy_changed")]]
        focus_policy_enum focus_policy() const;

        /// @brief Install the policy that decides how this item can receive focus.
        /// @param policy The new policy; the default is no_focus.
        /// @note An item that cannot hold the focus must not keep it: after a real change the setter
        ///       drops the focus when !is_focusable() (the request is set_focused(false), which the
        ///       authority answers with one focused_event() when this item really held the focus).
        /// @note Order: state, signal, then the focus drop. An observer of focus_policy_changed()
        ///       therefore sees the new policy before the authority reports the resulting clear.
        void set_focus_policy(focus_policy_enum policy);

        /// @brief Whether this item can hold focus: visible in the window, enabled, and not
        ///        no_focus.
        /// @note This is the filter the Tab chain applies; the whole subtree of an invisible or
        ///       disabled item is skipped before this is even asked.
        bool is_focusable() const;

        /// @brief Ask the world to focus or unfocus this item (the REQUEST side of the two focus
        ///        APIs; the management side is ui::world_t::set_focus()).
        /// @param focused true asks the world to focus this item; false asks it to let the focus go
        ///        when this item holds it.
        /// @note The call asks the ui::world_t this item belongs to (item_t::world(), the tree's
        ///       root) to set_focus(this, focused). No world means the call is a documented no-op,
        ///       and the world answers an invalid request (not focusable, or outside its tree) by
        ///       changing nothing.
        /// @note The visible focus copy is written by the world's focused_event_t, never here; this
        ///       command is what the reflected `focused` property writes through, so a reflection
        ///       write takes the same arbitration as the direct call.
        /// @note NON-virtual: a subclass changes the arbitration by overriding the world's set_focus(),
        ///       never by hiding this request.
        void set_focused(bool focused);
        /// @}

        /// @brief Map a point from this item's coordinates to the top-level (global) coordinates.
        /// @param point The point in this item's local coordinates.
        /// @return The point in the coordinate system of the topmost item of the chain (the sum of
        ///         every geometry origin up to, and including, the topmost item).
        /// @note The walk stops at the first ancestor that is not an item: a non-item object has no
        ///       coordinate system to contribute.
        /// @note The default returns @p point unchanged: item_t is not placed, so it contributes no
        ///       coordinate of its own (item2d_t overrides this with the parent-chain accumulation).
        virtual ::hwshqtb::gui::point_t map_to_global(::hwshqtb::gui::point_t point) const;

        /// @brief The inverse of map_to_global().
        /// @param point The point in global coordinates.
        /// @return The point in this item's local coordinates.
        /// @note The default returns @p point unchanged, for the reason in map_to_global().
        virtual ::hwshqtb::gui::point_t map_from_global(::hwshqtb::gui::point_t point) const;

        /// @brief This item's state changed and it wants to be repainted.
        ///
        /// Every setter that changes something visible calls this. The item layer owns NO damage record
        /// and schedules no frame: an item that is not a widget has no pixels, so "needs a repaint" is
        /// only meaningful to a subclass that can actually render. widget_t overrides this to record the
        /// damage and to ask its host for a frame.
        /// @note The default does nothing, which is correct for a non-visual item (a spacer, a model
        ///       node): it has nothing to repaint.
        virtual void notify_repaint();

        /// @brief The object that receives this tree's host requests.
        /// @param receiver The host object; nullptr removes it. Not owned.
        /// @note Two event types reach it: an update_request_event_t (QEvent::UpdateRequest) when the
        ///       tree needs a frame, and a scroll_event_t when pixels want to move. This is the ONLY
        ///       pointer the tree keeps to the outside world.
        /// @note Stored on the ROOT of the tree; a non-root item forwards to its root, so a leaf can ask
        ///       without walking the tree itself.
        void set_request_receiver(::hwshqtb::metaobject::object_t* receiver) noexcept;

        /// @brief The object that receives this tree's host requests, or nullptr.
        /// @return The receiver set on this item's root.
        /// @note noexcept.
        ::hwshqtb::metaobject::object_t* request_receiver() const noexcept;

        /// @brief The number of ITEM children (plain object_t children are not counted).
        std::size_t item_count() const;

        /// @brief The @p index-th item child in child order (the object tree's order).
        /// @param index The zero-based item-child index; out of range gives nullptr.
        /// @return The child item, or nullptr when there is no such item child.
        item_t* item_at_index(std::size_t index) const;

        /// @brief Record this item's world on the whole subtree of an adopted item child.
        /// @param child The attached child; a non-item child (a controller, a model) is ignored.
        /// @note The write side of world() for the item-to-item attachment: the parent is the only
        ///       side that sees the adoption, so the WHOLE existing subtree of @p child adopts this
        ///       item's world here.
        /// @note Hidden from the meta-info: an internal tree hook, not scriptable API.
        [[= ::hwshqtb::metaobject::make_hidden()]]
        void child_added(::hwshqtb::metaobject::object_t* child) override;

        /// @brief Clear the world pointer of the whole subtree of a released item child.
        /// @param child The detached child; a non-item child is ignored.
        /// @note The release side of world(): nothing below @p child belongs to this item's tree any
        ///       more, so the whole subtree is stamped with nullptr.
        /// @note The hook runs from ~object_t() as well, where the child's dynamic type is already
        ///       object_t: a child that no longer answers is_item() is treated as a non-item.
        /// @note Hidden from the meta-info for the same reason as child_added().
        [[= ::hwshqtb::metaobject::make_hidden()]]
        void child_removed(::hwshqtb::metaobject::object_t* child) override;

        /// @brief Whether this object is an item; always true for item_t (and for every widget).
        /// @note The core-layer contract: is_item() == true implies an item_t, so the ui layer may
        ///       static_cast after this check.
        /// @note Hidden from the meta-info, like the base declaration: not scriptable API.
        [[= ::hwshqtb::metaobject::make_hidden()]]
        bool is_item() const noexcept override {
            return true;
        }

        /// @brief Whether this object is a 2D item (an item with an axis-aligned rectangle
        ///        placement).
        /// @return false for item_t and for a dimension subclass that is not 2D; true for
        ///         item2d_t.
        /// @note The marker every 2D traversal asks for (children, painting, hit testing). It has
        ///       the shape and the rationale of is_item(): a type check, never a behaviour switch.
        /// @note Hidden from the meta-info, like is_item().
        [[= ::hwshqtb::metaobject::make_hidden()]]
        virtual bool is_item2d() const noexcept {
            return false;
        }

        /// @brief The world this item belongs to, or nullptr when it belongs to none.
        /// @return The nearest ui::world_t the item is attached to (the tree's root); nullptr when
        ///         the parent chain reaches no world (no parent, or a non-item parent).
        /// @note This is an EXPLICIT pointer maintained by the parent-side attachment hooks, not a
        ///       walk of the parent chain: child_added() stamps the adopted subtree and
        ///       child_removed() clears the released one, both through assign_world().
        /// @note noexcept.
        world_t* world() const noexcept;

        /// @brief Where this item sits in its parent's coordinate system.
        /// @return The dimension's own placement; the shared "not placed" default for an item that
        ///         occupies no region of its own (a plain container item).
        /// @note This is the COVARIANT accessor: a dimension subclass narrows the return type
        ///       (item2d_t answers const item2d_placement_t&).
        /// @note noexcept.
        virtual const item_placement_t& placement() const noexcept;

        /// @brief The deepest item hit by @p ray, or nullptr when nothing was hit.
        /// @param ray The picking ray, in THIS item's coordinates.
        /// @return The hit item, or nullptr when the ray misses this item and every descendant.
        /// @note The caller treats nullptr as "the ray is on this item itself" only after it has
        ///       checked rect().contains(ray.pixel_origin()); the implementation answers for its
        ///       subtree alone.
        /// @note The default answers nullptr: an item that owns no points (a plain container) is not
        ///       hit-testable, and the traversal then falls back to the parent.
        virtual item_t* hit(const ::hwshqtb::gui::ray_t& ray) const;

        /// @brief Deliver one device-plane pointer step to this item (the convenience form of
        ///        device_event()).
        /// @param pointer The pointer state, already in this item's coordinates.
        /// @return true when the item consumed the step.
        /// @note Non-virtual: the ONE pointer extension point is device_event(). This form builds a
        ///       stack event, dispatches it synchronously and answers with the event's accept bit.
        /// @note The event borrows its payload, so this call is synchronous only.
        bool device(const ::hwshqtb::gui::pointer_t& pointer);

        /// @brief Deliver one plane-less input step to this item (the convenience form of
        ///        input_event()).
        /// @param input The key/text/wheel payload of the step.
        /// @return true when the item consumed the step.
        /// @note Non-virtual: the ONE plane-less extension point is input_event(). This form builds a
        ///       stack event, dispatches it synchronously and answers with the event's accept bit.
        /// @note A caller is responsible for the ROUTING decision (keys and text belong to the focus
        ///       item, the wheel to the item under the pointer); this entry only delivers.
        bool input(const ::hwshqtb::gui::input_t& input);

        /// @brief Event entry point: dispatch an item-level state event to its handler
        ///        (QObject::event's counterpart).
        /// @param event The event; nullptr answers false.
        /// @return true when an item-level ui event was dispatched, or when object_t::event() handled
        ///         another type; false when nobody handled it.
        /// @note An item-level state event is handled HERE, inside this call: the matching virtual
        ///       handler runs synchronously, so the state and the reaction cannot be observed apart.
        /// @note Every other type falls through to object_t::event() unchanged, which is what keeps
        ///       the meta-call / timer / child behaviour of the core layer working. The 2D state
        ///       events are handled one level down, by item2d_t::event().
        bool event(::hwshqtb::metaobject::event_t* event) override;

        /// @brief Emitted when set_visible() actually changes the visibility.
        /// @param visible The new value.
        SIGNAL(void visible_changed(bool visible) const)

        /// @brief Emitted when set_enabled() actually changes the enabled state.
        /// @param enabled The new value.
        SIGNAL(void enabled_changed(bool enabled) const)

        /// @brief Emitted when set_focus_policy() actually changes the focus policy.
        /// @param policy The new policy.
        SIGNAL(void focus_policy_changed(focus_policy_enum policy) const)

    protected:
        /// @brief Construct an item with no parent.
        /// @note Protected on purpose: with every operation defaulted, a directly constructed item_t
        ///       would be a silent no-op in the tree — it paints nothing, owns no points and consumes
        ///       no input. An item that takes part in a visual tree is a subclass (widget_t, a host,
        ///       a custom visual element); the base itself is not instantiable.
        item_t() = default;

        /// @brief Handle one device-plane pointer step (the event form of device()).
        /// @param event The step; event->pointer().position is already in this item's coordinates.
        /// @note This is the pointer EXTENSION POINT. A subclass reads
        ///       event->pointer().position/.buttons/.button/.pressed/.released (and its modifiers) and
        ///       consumes the step with accept() when it owns it. The default does nothing — a
        ///       non-interactive item consumes nothing, so the accept bit stays false.
        /// @note One input step carries ONE class of input: a pointer step arrives as a device event,
        ///       a key/text/wheel step as an input event, never both.
        /// @note The event borrows its payload, so it is only meaningful inside this call: it can be
        ///       dispatched synchronously but never posted.
        /// @note Hidden from the meta-info: an internal tree hook, not scriptable API.
        [[= ::hwshqtb::metaobject::make_hidden()]]
        virtual void device_event(::hwshqtb::gui::device_event_t* event);

        /// @brief Handle one plane-less input step (the event form of input()).
        /// @param event The step; event->input() carries the key/text/wheel/modifier payload.
        /// @note This is the plane-less EXTENSION POINT. The default does nothing — a non-interactive
        ///       item consumes nothing, so the accept bit stays false.
        /// @note One input step carries ONE class of input: a plane-less step arrives as an input
        ///       event, a pointer step as a device event, never both.
        /// @note The event borrows its payload, so it is only meaningful inside this call.
        /// @note Hidden from the meta-info: an internal tree hook, not scriptable API.
        [[= ::hwshqtb::metaobject::make_hidden()]]
        virtual void input_event(::hwshqtb::gui::input_event_t* event);

        /// @brief Draw this item's own content for the frame carried by @p event.
        /// @param event The paint event; event.painter() is already translated to this item and
        ///        clipped to its rect().
        /// @note This is an EXTENSION POINT: the default draws nothing, so an item whose pixels are
        ///       produced elsewhere (a container that only arranges children, a spacer) has nothing
        ///       to override. The dispatch belongs to the parent: widget_t::event() runs this virtual
        ///       for the widget's own pixels, and widget_t::send_paint() prepares the event for an
        ///       item child (a container that paints one child itself does the same around its own
        ///       mapping).
        /// @note Hidden from the meta-info: an internal tree hook, not scriptable API. A reflected
        ///       virtual would add an entry to every derived class's table.
        [[= ::hwshqtb::metaobject::make_hidden()]]
        virtual void paint_event(paint_event_t* event);

        /// @brief React to this item having gained or lost the keyboard focus.
        /// @param event The event; event->has_focus() is the new state.
        /// @note This hook is deliberately EMPTY and stays on the item layer: the state (the visual
        ///       copy a widget paints) is ui::widget_t's, but the focus AUTHORITY dispatches the
        ///       event to any focus station, and a station need not be a widget. ui::im_host_t, an
        ///       item2d_t, only reacts here: losing the outer focus clears its inner one. A subclass
        ///       that needs a reaction overrides it; a widget that paints a focus ring overrides
        ///       widget_t::focused_event() instead.
        /// @note The authority dispatches it exactly once per change, the lost-focus call before the
        ///       gained-focus call of the new item.
        /// @note Hidden from the meta-info for the same reason as paint_event().
        [[= ::hwshqtb::metaobject::make_hidden()]]
        virtual void focused_event(focused_event_t* event);

        /// @brief React to the item's visibility flag having changed.
        /// @param event The event; event->visible() is the new state.
        /// @note This is the item's OWN reaction, fired before visible_changed() reaches the
        ///       observers. widget_t overrides it to ask its host for a frame.
        /// @note Hidden from the meta-info for the same reason as paint_event().
        [[= ::hwshqtb::metaobject::make_hidden()]]
        virtual void visible_event(visible_event_t* event);

        /// @brief React to the item's enabled flag having changed.
        /// @param event The event; event->enabled() is the new state.
        /// @note This is the item's OWN reaction, fired before enabled_changed() reaches the
        ///       observers. widget_t overrides it to ask its host for a frame.
        /// @note Hidden from the meta-info for the same reason as paint_event().
        [[= ::hwshqtb::metaobject::make_hidden()]]
        virtual void enabled_event(enabled_event_t* event);

        /// @brief Record @p world on @p item and every item in its subtree (the WRITE side of
        ///        item_t::world()).
        /// @param item The subtree root to stamp.
        /// @param world The world to record; nullptr clears the pointer.
        /// @note Only the parent-side attachment hooks call this: the parent is the side that knows
        ///       which world an adopted or released subtree belongs to, and the whole subtree must
        ///       agree on the answer.
        /// @note Hidden from the meta-info: internal tree bookkeeping, not a method table entry.
        [[= ::hwshqtb::metaobject::make_hidden()]]
        static void assign_world(item_t& item, world_t* world) noexcept;

        /// @brief Whether the item is visible (written by set_visible()).
        bool _visible = true;
        /// @brief Whether the item is enabled (written by set_enabled()).
        bool _enabled = true;

    private:
        /// @brief How this item can receive keyboard focus (no_focus by default).
        focus_policy_enum _focus_policy = focus_policy_enum::NO_FOCUS;

        /// @brief The object that receives this tree's host requests, or nullptr.
        /// @note Set on the root; request_receiver() walks up to it.
        ::hwshqtb::metaobject::object_t* _request_receiver = nullptr;

        /// @brief The world this item belongs to, or nullptr; item_t::world() reads it.
        /// @note Written only through assign_world() from the parent-side attachment hooks.
        world_t* _world = nullptr;

        /// @brief The paint traversal: a container hands its item children the pass it is painting.
        /// @note paint_event() is protected (a subclass overrides it), so the container that RECURSES
        ///       over its children must be allowed to call it on them. A friend declaration covers the
        ///       class's own member functions only, NOT its subclasses — a container that paints a
        ///       non-child item through the same entry (a viewport forwarding to its content) therefore
        ///       has to be named here as well.
        friend class widget_t;
        friend class viewport_t;
        /// @brief The world is an OBJECT parent, not an item parent: its attachment hooks are the one
        ///        place outside item_t that stamps (and clears) the stored world pointer of a whole
        ///        subtree, so it needs the write side of item_t::world().
        friend class world_t;
    };

    /// @brief The focus author is a single pointer to the world the item belongs to (plus the request
    ///        receiver): the item itself stores no handler, no sink and no focus flag, so it stays
    ///        within this budget.
    static_assert(sizeof(item_t) <= 64, "item_t grew past its focus-budget");
}

#endif
