#ifndef HWSHQTB__UI__WORLD_T_H
#define HWSHQTB__UI__WORLD_T_H

/// @file world_t.h
/// @brief world_t: the container of an ordered top-level item list and the WHOLE input session of
///        that tree (hit testing, bubbling, the pointer cursor, hover and the keyboard focus).

#include <cstddef>
#include <vector>

#include "hwshqtb/gui/interaction_t.h"
#include "hwshqtb/metaobject/object_pointer_t.h"
#include "hwshqtb/metaobject/object_t.h"
#include "hwshqtb/ui/export.h"
#include "hwshqtb/ui/item2d_t.h"

namespace hwshqtb::gui {
    class window_t;
    class focus_out_event_t;
    class leave_event_t;
    class resize_event_t;
}

namespace hwshqtb::metaobject {
    class update_request_event_t;
}

namespace hwshqtb::ui {
    /// @brief The container of one ordered top-level item list and the host the tree's requests reach.
    ///
    /// @par A container, not an item
    /// A world is a plain object_t: it owns the ordered list of its top-level items and is the object
    /// parent they share, but it has no visibility, no rectangle and no placement, and nothing paints
    /// or hit-tests the world itself. The top-level items are the whole content.
    ///
    /// @par The content list
    /// The content is an ordered list of top-level items: the list order is the drawing order, and hit
    /// testing walks it in reverse (the item added last is on top). Each entry is an OBJECT child of
    /// this world, so the object tree owns it and ~object_t() removes the entry through
    /// child_removed(); add_item() / remove_item() / clear_items() move entries in and out. A ray that
    /// misses every top-level item misses the world too, so hit() answers nullptr.
    ///
    /// @par Where a top-level item lives
    /// A top-level 2D item's geometry() is its rectangle in this world's coordinates: the world paints
    /// it there, hit-tests there and maps pointer steps from there, so painting, hit testing and
    /// routing agree whatever the rectangle's origin is. A non-2D top-level item has no world
    /// rectangle: it receives the paint pass and the picking ray unchanged.
    ///
    /// @par The input session lives here
    /// The world owns the one input session of its tree: dispatch_input() splits one raw
    /// gui::interaction_t step into the two item events (gui::device_event_t / gui::input_event_t) and
    /// routes them — hit testing, bubbling, the pointer delivery cursor, hover and keyboard focus.
    /// There is no separate session object: a world IS its tree's focus authority and pointer session.
    ///
    /// @par The two focus APIs
    ///  - world_t::set_focus(item_t*, bool) is the MANAGEMENT side: only a world can move the focus.
    ///    The default implementation is the single-focus policy (see its note); a subclass overrides
    ///    it for a different policy (several foci, a focus stack, ...).
    ///  - item_t::set_focused(bool) is the REQUEST side: it asks the world this item belongs to
    ///    (item_t::world()) to set_focus(this, focused). Without a world it is a no-op.
    ///
    /// @par What it drives
    ///  - timer_event(): the frame. A tick reaches this object through the object_t timer machinery;
    ///    what one tick does (fixed steps, simulation, animation) belongs to the caller, not here.
    ///  - paint_event(): the frame's drawing, a plain virtual entry (the world is not an item, so this
    ///    is not an item hook). The pass is relayed UNCHANGED to every visible top-level item in list
    ///    order; a subclass that owns 3D content adds its own rendering in the same override.
    ///
    /// @par What it does NOT have
    /// No layout, no damage record and no item geometry of its own: each top-level item knows its own
    /// arrangement, and a 2D item keeps its own damage record and traverses its own subtree. There is
    /// also no window API forwarding beyond window(): this class composes no window.
    ///
    /// @par Two constructors
    ///  - world_t() has no window: for offscreen use a caller that already owns a painter, and for
    ///    embedding the world into a window it creates and drives itself.
    ///  - world_t(window) borrows a window the caller owns. The caller's window subclass forwards its
    ///    paint hook to paint_event() and dispatches each input event (gui::device_event_t /
    ///    gui::input_event_t) to this object's event(); this object splits it back into the raw
    ///    interaction_t its session consumes. A subclass that OWNS its window attaches it through the
    ///    protected set_window() (see widget_world_t).
    ///
    /// @par Ownership
    /// The world OWNS its top-level items: each one is an object child of this world and is destroyed
    /// with the object tree. add_item() adopts (detaching a previous parent first); remove_item()
    /// releases one item to the caller without destroying it; clear_items() releases every entry. A
    /// caller that replaces its content destroys the released items itself. The session state is
    /// cleared BEFORE items leave or die, so a focus-lost report can never reach a dead item.
    class HWSHQTB_UI_EXPORT world_t: public ::hwshqtb::metaobject::object_t {
        OBJECT

    public:
        /// @brief Create a world with no window (offscreen use and embedding).
        /// @note window() answers nullptr; repaint requests from the content are dropped, because
        ///       there is no window to schedule a frame on — the caller drives paint_event() itself.
        world_t();

        /// @brief Attach to a window the caller owns.
        /// @param window The window; the caller keeps ownership and must outlive this world.
        /// @note This class lays out no content: the top-level items keep the geometry the caller gave
        ///       them, in the window's coordinates. The caller's window subclass forwards its paint
        ///       hook to paint_event() and dispatches each input event (gui::device_event_t /
        ///       gui::input_event_t) to this object's event().
        explicit world_t(::hwshqtb::gui::window_t& window);

        /// @brief Clear the session and destroy every top-level item.
        /// @note The focus is cleared (one focused_event() with has_focus() false) and the pointer
        ///       cursor given back BEFORE the tree goes, so no report reaches a dead item.
        ~world_t() override;

        world_t(const world_t&) = delete;
        world_t& operator=(const world_t&) = delete;
        world_t(world_t&&) = delete;
        world_t& operator=(world_t&&) = delete;

        /// @brief Append @p item to the top-level content list, as the TOPMOST item.
        /// @param item The item to adopt; nullptr is a no-op. An item that already has a parent is
        ///        detached from it first; an item that is already one of this world's top-level items
        ///        is not added twice.
        /// @note The list order is the drawing order: a later item is painted over an earlier one and
        ///       hit first (hit testing walks the list in reverse).
        /// @note A 2D item's geometry() is its rectangle in the WORLD's coordinates: it is painted
        ///       there, hit-tested there and its pointer steps are mapped from there (see the class
        ///       note). The caller places it; this class has no layout.
        /// @note The item becomes an object child of this world (set_parent(this)), so the object tree
        ///       owns it and item_t::world() stamps it and its whole subtree. The world keeps a plain
        ///       pointer, and child_removed() erases it again when the object dies or is detached.
        /// @note This world becomes the request receiver of the adopted item's whole subtree, so a
        ///       repaint or scroll request from any item of it reaches this object.
        void add_item(item_t* item);

        /// @brief Remove @p item from the top-level content list WITHOUT destroying it.
        /// @param item The item to release; nullptr and an item that is not in this list are no-ops.
        /// @note The item is detached (item_t::world() of it and of its whole subtree is cleared) and
        ///       the caller owns it afterwards.
        /// @note The request channel stored on the item is dropped as it leaves, so a released item
        ///       can never send a host request to a world that may die first.
        /// @note The session's focus, pointer cursor and hover cursor are dropped BEFORE the item
        ///       leaves, while it is still alive: a focus-lost report must never reach a dead item.
        void remove_item(item_t* item);

        /// @brief Remove every top-level item from the content list without destroying any of them.
        /// @note The session is dropped first, exactly as remove_item() does for one item; the caller
        ///       owns every removed item afterwards and destroys the ones it does not keep.
        /// @note Each released item's request channel is dropped as it leaves, like remove_item().
        void clear_items();

        /// @brief The number of live top-level items in the content list.
        /// @return The count; 0 when the world has no content.
        /// @note This is the CONTENT-list count, not item_t::item_count(): a child of a top-level item
        ///       is not counted here (it belongs to its own container).
        /// @note noexcept.
        std::size_t item_count() const noexcept;

        /// @brief The @p index-th live top-level item, in drawing order.
        /// @param index The zero-based list index (0 is painted first and hit last).
        /// @return The item, or nullptr when @p index is out of range.
        /// @note noexcept.
        item_t* item_at(std::size_t index) const noexcept;

        /// @brief Record this world on the whole subtree of the item child that just attached.
        /// @param child The attached child; a non-item child (a controller, a model) is ignored.
        /// @note The TOP-level attachment point: a top-level item's parent is the world itself (an
        ///       object parent, not an item parent), so the hook that carries the world lives here;
        ///       the item side can only pass on the world it already has.
        /// @note Hidden from the meta-info: an internal tree hook, not scriptable API.
        [[= ::hwshqtb::metaobject::make_hidden()]]
        void child_added(::hwshqtb::metaobject::object_t* child) override;

        /// @brief Clear this world from the whole subtree of the item child that just detached.
        /// @param child The detached child; a non-item child is ignored.
        /// @note Also drops the detached item's request channel: the channel names this world as the
        ///       host, so it must not outlive the item's list membership.
        /// @note The hook runs from ~object_t() as well, where the child's dynamic type is already
        ///       object_t: a child that no longer answers is_item() is treated as a non-item.
        /// @note Hidden from the meta-info for the same reason as child_added().
        [[= ::hwshqtb::metaobject::make_hidden()]]
        void child_removed(::hwshqtb::metaobject::object_t* child) override;

        /// @name Input session
        /// @{
        /// @brief Route one raw window input step into this world's top-level content.
        /// @param step The raw step the window built (window_t::input_step()); its pointer position is
        ///        in the world's coordinates, which the content shares.
        /// @return true when the content consumed the step (or the session itself consumed it as a
        ///         Tab focus move).
        /// @note This is the window-adapter landing point: it SPLITS the raw step into the item
        ///       events (gui::device_event_t / gui::input_event_t) and delivers them.
        /// @note A no-op returning false when the world has no content.
        /// @note A subclass that owns the device overrides this to react to the consumed step (a
        ///       consumed step asks for the frame there); the override must keep this return value.
        virtual bool dispatch_input(const ::hwshqtb::gui::interaction_t& step);

        /// @brief The item that currently holds the focus, or nullptr.
        /// @note This is the session's ONE focus cursor under the default policy; a subclass with
        ///       another policy may hold more and report one of them here.
        item_t* focus_item() const;

        /// @brief Focus @p item, or clear the focus it holds (the management side of the two focus
        ///        APIs; the request side is item_t::set_focused()).
        /// @param item The item to focus, or nullptr to clear whatever holds the focus. It must be a
        ///        2D item of this world's content tree and (for @p focused) focusable: is_focusable()
        ///        and in this tree. An invalid request changes nothing.
        /// @param focused true to focus @p item, false to let @p item give the focus back. A clear is
        ///        honoured only for the item that actually holds the focus: asking from an unfocused
        ///        item is a no-op, which is what makes item_t::set_focused(false) harmless.
        /// @note DEFAULT POLICY — single focus: the world holds at most one focus, so focusing a new
        ///       item first reports the old one lost. A world of a different shape (several foci, a
        ///       focus stack) overrides this; the request side and the focused_event_t contract stay
        ///       the same.
        /// @note Reports every real change by dispatching focused_event_t exactly once per item, the
        ///       lost-focus event BEFORE the gained-focus event. It records the new cursor before the
        ///       lost-focus event is dispatched, so a handler of that event already asks focus_item()
        ///       about the new item (an inner session mirrors the move from that answer).
        /// @note A press edge also moves the focus: see dispatch_input()'s click-focus rule.
        virtual void set_focus(item_t* item, bool focused = true);

        /// @brief Move the focus to the next focusable item in depth-first order (wraps).
        /// @note With no current focus, focuses the first focusable item; with none at all, does
        ///       nothing.
        void focus_next();

        /// @brief Move the focus to the previous focusable item in depth-first order (wraps).
        void focus_previous();

        /// @brief The item that receives the pointer steps of the held press, or nullptr.
        /// @note Set by the implicit grab a press starts and cleared once the release was delivered
        ///       (or by clear_input_state()). This is THIS session's delivery cursor, not a copy of
        ///       any item state; the cursor target is an item, not a widget (a host can be one too).
        /// @note The guarded pointer turns null when the item is deleted.
        item2d_t* mouse_target() const;
        /// @}

        /// @brief The frame's drawing: relay the paint event to every visible top-level item.
        /// @param event The pass; with no window this is how a caller paints the world offscreen
        ///        (build the event on a painter and call this directly).
        /// @note Each 2D top-level item is painted like a container paints a child: the painter is
        ///       translated to the item's world origin and clipped to its rectangle, and the damage is
        ///       translated into the item's coordinates and narrowed by that rectangle. A non-2D item
        ///       receives the pass unchanged (it has no world rectangle).
        /// @note A hidden top-level item paints nothing (the same rule as the paint traversal), and a
        ///       world without content paints nothing at all.
        /// @note This is a plain virtual entry, not an item hook: a world is no item, so the caller that
        ///       owns the device (a window adapter) or the offscreen painter hands it the pass. Public
        ///       because it is both the landing point and the offscreen entry.
        virtual void paint_event(paint_event_t* event);

        /// @brief The topmost item hit by @p ray: the top-level items in reverse order.
        /// @param ray The picking ray, in this world's coordinates.
        /// @return The deepest hit item of the topmost top-level item that claims the ray; that
        ///         top-level item itself when the ray is inside it but no deeper item claims it;
        ///         nullptr when the ray misses every top-level item.
        /// @note The list is walked in REVERSE: the item added last is painted last (on top), so it is
        ///       asked first.
        /// @note A 2D top-level item is asked with the ray translated into its own coordinates (its
        ///       geometry() is its rectangle in this world's coordinates), so a non-zero origin needs
        ///       no special case here.
        /// @note A world is no item: it owns no points of its own, so empty space is a MISS and the
        ///       answer is nullptr, never the world itself.
        virtual item_t* hit(const ::hwshqtb::gui::ray_t& ray) const;

        /// @brief Receive one host request from the tree and dispatch it (the object_t event function).
        /// @param event The event; PAINT, UI_DEVICE, UI_INPUT and UI_SCROLL are consumed here.
        /// @return true when the event belonged to this host.
        /// @note Every item of the content subtree reaches this world through
        ///       item_t::request_receiver(), so a repaint request arrives as an
        ///       update_request_event_t and a pixel move as a ui::scroll_event_t. With no window there
        ///       is nothing to schedule or shift, so both are dropped: the caller drives the frame
        ///       itself (the offscreen contract) and calls the public paint_event() with a real pass.
        /// @note A device / plane-less input event is handed to device_event() / input_event(), which
        ///       rebuild the raw step the session consumes (a borrowed window's adapter may dispatch
        ///       either event form here).
        /// @note The lifecycle events the window dispatches (resize, focus loss, pointer leave) are
        ///       handed to their handlers; a paint payload (paint_event_t, type PAINT) is NOT an entry
        ///       point of this function: the frame calls the public paint_event() with it.
        bool event(::hwshqtb::metaobject::event_t* event) override;

        /// @brief The window this world borrowed, or nullptr in a world with no window.
        /// @note noexcept. This is the escape hatch for anything the world does not forward; the world
        ///       forwards no other window API.
        /// @note A subclass that owns its window attaches it through set_window() and may hide this
        ///       accessor with its own reference-returning form (widget_world_t does).
        ::hwshqtb::gui::window_t* window() const noexcept;

        /// @brief Report that the world's content changed and ask for the next frame.
        /// @note A world is FRAME-DRIVEN, so its whole client area is the damage of every frame it
        ///       asks for: partial damage is the retained 2D host's optimization. This marks the whole
        ///       client area and schedules the pass that draws it.
        /// @note A no-op when no window is attached (the offscreen contract: the caller drives the
        ///       frame itself).
        /// @note A plain member of the world (a world is no item, so there is no item host hook it
        ///       overrides); a subclass's frame driver calls it after changing content.
        void notify_repaint();

    protected:
        /// @brief Attach (or detach) the window this world drives.
        /// @param window The window; nullptr detaches. Not owned.
        /// @note For a subclass that CREATES its own window: the window cannot be passed to the base
        ///       class constructor from the subclass's member initialiser, so it is attached here once
        ///       the adapter knows its host. The borrow constructor already records its window.
        void set_window(::hwshqtb::gui::window_t* window) noexcept;

        /// @brief One frame of simulation; the default does nothing.
        /// @param event The timer event; the timer id and the tick's timestamp are on it.
        /// @note This is the "frame" landing point: start_timer() on this world makes every tick land
        ///       here, and a subclass that owns simulation state overrides this to advance it. The
        ///       world itself advances nothing, so the default is empty.
        void timer_event(::hwshqtb::metaobject::timer_event_t* event) override;

        /// @brief Move the window's pixels for a scroll request and schedule the repaint of the band.
        /// @param event The scroll request; its area is in window coordinates.
        /// @note This is the handler of ui::scroll_event_t: the world shifts the already-painted pixels
        ///       and asks for the next frame, and a world with no window drops the request (the
        ///       offscreen contract: the caller paints).
        /// @note Hidden from the meta-info: an internal tree hook, not scriptable API.
        [[= ::hwshqtb::metaobject::make_hidden()]]
        virtual void scroll_event(scroll_event_t* event);

        /// @brief Route one device-plane pointer step the window reported into the top-level content.
        /// @param event The pointer event; its accept bit answers whether the content consumed it.
        /// @note The payload is rebuilt into the raw interaction_t the session consumes: its position
        ///       is in this world's coordinates and the delivery maps it into each top-level item's
        ///       own coordinates, so a top-level item at a non-zero origin needs no adjustment here.
        ///       The session owns hit testing, bubbling, the pointer cursor and the Tab chain. The accept
        ///       bit is set only when the session reports consumption: the world has no pixels and no
        ///       interaction of its own, so it deliberately consumes nothing that the content did not
        ///       consume.
        /// @note The device_event_t form of the window's input; world_t::event() hands it here.
        virtual void device_event(::hwshqtb::gui::device_event_t* event);

        /// @brief Route one plane-less input step the window reported into the top-level content.
        /// @param event The input event; its accept bit answers whether the content consumed it.
        /// @note The payload is rebuilt into the raw interaction_t the session consumes; the session
        ///       picks the target (the focus item for keys and text, the item under the pointer for
        ///       the wheel). See device_event() for the accept contract.
        /// @note The input_event_t form of the window's input; world_t::event() hands it here.
        virtual void input_event(::hwshqtb::gui::input_event_t* event);

        /// @brief A frame is due: mark the world's whole client area and schedule its pass.
        /// @param event The repaint request; it carries no payload.
        /// @note This is the handler of update_request_event_t: the tree's update() reaches the host
        ///       as this request, and the handler publishes the damage and asks the window for the
        ///       frame. A world with no window does nothing (the offscreen contract: the caller paints).
        /// @note Hidden from the meta-info: an internal tree hook, not scriptable API.
        [[= ::hwshqtb::metaobject::make_hidden()]]
        virtual void update_request_event(::hwshqtb::metaobject::update_request_event_t* event);

        /// @brief The window lost the keyboard focus: drop this session's pointer state.
        /// @param event The focus-out event; it carries no payload.
        /// @note The pointer session ends with the focus: no later pointer step can clear what the last
        ///       one set. The world is the ONE place that maintains and clears hover; a view never does.
        /// @note Hidden from the meta-info: an internal tree hook, not scriptable API.
        [[= ::hwshqtb::metaobject::make_hidden()]]
        virtual void focus_out_event(::hwshqtb::gui::focus_out_event_t* event);

        /// @brief The pointer left the client area: drop this session's pointer state.
        /// @param event The leave event; it carries no payload.
        /// @note The same end of the same session as a focus loss: no later pointer step can reach the
        ///       tree through the window, so the state is cleared here.
        /// @note Hidden from the meta-info: an internal tree hook, not scriptable API.
        [[= ::hwshqtb::metaobject::make_hidden()]]
        virtual void leave_event(::hwshqtb::gui::leave_event_t* event);

        /// @brief The client area was resized: the default does nothing.
        /// @param event The resize event; its size is the new client-area extent in pixels.
        /// @note A world lays out no content (the caller places the top-level items), so the base
        ///       handler is empty. A world whose content must follow the window overrides this (the
        ///       widget host re-lays its root out here).
        /// @note Hidden from the meta-info: an internal tree hook, not scriptable API.
        [[= ::hwshqtb::metaobject::make_hidden()]]
        virtual void resize_event(::hwshqtb::gui::resize_event_t* event);

        /// @brief Drop this session's pointer state: the delivery cursor and the hover.
        /// @note Runs from the focus-out and leave handlers; the window adapter does not call it
        ///       directly, because dispatch_input() only sees steps that arrive.
        /// @note The captured item is told the session ended by ONE synthetic device step delivered
        ///       through the normal delivery path: a release with no button held at a point outside
        ///       the item's own rectangle. A control therefore clears its pressed appearance without
        ///       the step becoming a click, and an inner session (an immediate host) gives its
        ///       delivery cursor back, so the next press is delivered normally.
        void clear_input_state();

    private:
        /// @brief The topmost visible/enabled item of the content at @p world_point.
        /// @return The target item, or nullptr when the point is outside every top-level item.
        item2d_t* hit_test(::hwshqtb::gui::point_t world_point) const;

        /// @brief Whether @p item belongs to this world's content tree (walks the ITEM parents and then
        ///        asks whether the topmost one is a child of this world).
        bool is_in_tree(const item_t& item) const;

        /// @brief Move the focus one step along the depth-first chain of focusable items.
        /// @param delta +1 for the next, -1 for the previous.
        void focus_step(int delta);

        /// @brief Move the focus to @p target or its nearest click-focusable ancestor.
        /// @param target The item under the press (nullptr when the press is outside the content).
        /// @note Only CLICK_FOCUS / STRONG_FOCUS items that are focusable qualify; when none does,
        ///       the current focus is left untouched.
        void focus_on_press(item2d_t* target);

        /// @brief Deliver one plane-less input event to @p target.
        /// @param payload The key/text/wheel payload, already routed.
        /// @param target The item the routing decision picked (focus item or hover target).
        /// @return true when the target consumed it (the event's accept bit).
        bool send_input(const ::hwshqtb::gui::input_t& payload, item2d_t* target);

        /// @brief Deliver one plane-less input event to @p start and bubble it to the item parents.
        /// @param payload The key/text/wheel payload, already routed.
        /// @param start The item under the pointer (the wheel routes this way).
        /// @return true when an item on the chain consumed it.
        /// @note The wheel is not positional, but the item it is handed to may be a content item that
        ///       leaves the scrolling to its container: the delivery walks the item parent chain like
        ///       a pointer step does, so the container that owns the scroll range still gets it.
        bool send_input_bubbling(const ::hwshqtb::gui::input_t& payload, item2d_t* start);

        /// @brief Deliver one device event to @p start and bubble it to the item parents.
        /// @param start The item the pointer delivery starts at (the grab target or the hit item).
        /// @param pointer The pointer payload; its position is rewritten per delivered item.
        /// @param world_point The pointer position in world coordinates (the bubble starts there).
        /// @return true when an item on the chain consumed it.
        bool send_device(item2d_t& start, ::hwshqtb::gui::pointer_t pointer,
                         ::hwshqtb::gui::point_t world_point);

        /// @brief Dispatch one hovered_event_t to @p item.
        /// @param item The item that enters or leaves hover.
        /// @param hovered The new state the event carries.
        /// @note A non-widget item handles it as a no-op (hover state is a widget state).
        void send_hover_event(item2d_t& item, bool hovered);

        /// @brief Clear the focus cursor (one focused_event() with has_focus() false).
        void clear_focus();

        /// @brief Drop the focus, the pointer cursor and the hover cursor together.
        /// @note The cursors point into the content tree: a caller that is about to detach or destroy
        ///       top-level items clears them FIRST, while every item is still alive, so a focus-lost
        ///       report reaches a live item and no cursor outlives its target.
        /// @note The hover cursor is dropped WITHOUT a hovered_event(): the item it named is leaving
        ///       the content, and the event would only report a state nobody will paint.
        void clear_session();

        /// @brief Mark the whole client area damaged and schedule a frame (no-op without a window).
        /// @note The two paths that ask for a frame — an update_request_event_t arriving through the
        ///       request receiver and notify_repaint() called by the world itself — share this one rule.
        void request_whole_frame();

        /// @brief The window this world borrows; nullptr in a world with no window.
        ::hwshqtb::gui::window_t* _window = nullptr;
        /// @brief The top-level items in drawing order (index 0 painted first, hit last).
        /// @note Each entry is an object child of this world and the world OWNS it; child_removed()
        ///       erases the entry by address, so the list never keeps a slot for a destroyed item.
        std::vector<item_t*> _items;
        /// @brief The focus item, guarded against deletion elsewhere.
        ::hwshqtb::metaobject::object_pointer_t<item2d_t> _focus;
        /// @brief The delivery cursor of this pointer session, guarded against deletion elsewhere.
        /// @note A press points it at the delivery target, the release clears it; it is the only
        ///       pointer state the session keeps and it mirrors no item state.
        ::hwshqtb::metaobject::object_pointer_t<item2d_t> _pointer;
        /// @brief The item that was told hovered == true last, guarded against deletion elsewhere.
        /// @note The state itself is ui::widget_t's presentation copy; this only remembers whom to
        ///       clear on the next move and is the wheel event's target.
        ::hwshqtb::metaobject::object_pointer_t<item2d_t> _hovered;
    };
}

#endif
