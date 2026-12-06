/// @file world_t.cpp
/// @brief world_t: the container of the ordered top-level item list and the whole input session
///        (routing, focus, pointer cursor, hover); it adapts a borrowed window and is no item itself.

#include "hwshqtb/ui/world_t.h"

#include <algorithm>
#include <cstddef>
#include <vector>

#include "detail/coordinate_mapping.h"
#include "detail/item_navigation.h"
#include "hwshqtb/gui/painter_t.h"
#include "hwshqtb/gui/region_t.h"
#include "hwshqtb/gui/window_t.h"
#include "hwshqtb/metaobject/core_application.h"
#include "hwshqtb/ui/ui_event_t.h"

namespace hwshqtb::ui {
    namespace {
        /// @brief Append the focusable items of @p item's subtree in depth-first pre-order order.
        /// @param item The subtree root.
        /// @param chain The chain to append to (parents before children, children in child order).
        /// @note Focus is an item property, so there is NO is_widget() filter on the PUSH: a widget
        ///       and an immediate host are peers in the chain.
        /// @note Only a widget is a traversal CONTAINER: an immediate host is a leaf item whose
        ///       children are its internal controls, so the outer chain does not descend into it.
        void collect_focus_chain(item2d_t& item, std::vector<item2d_t*>& chain) {
            if (!item.visible() || !item.enabled()) {
                return; // an invisible/disabled item hides its whole subtree from the Tab chain
            }
            if (item.is_focusable()) {
                chain.push_back(&item);
            }
            if (!item.is_widget()) {
                return; // a leaf item (ui::im_host_t): its children belong to its own focus level
            }
            for (std::size_t index = 0; index < item.item_count(); ++index) {
                item_t* const child = item.item_at_index(index);
                if (child->is_item2d()) {
                    collect_focus_chain(*static_cast<item2d_t*>(child), chain);
                }
            }
        }
    }

    world_t::world_t() = default;

    world_t::world_t(::hwshqtb::gui::window_t& window):
        _window(&window) { }

    world_t::~world_t() {
        // The session points into the tree that is about to go: clear it (one focus lost event, the
        // pointer and hover cursors) while the items are still alive.
        clear_session();
        // The top-level items are object children, so the object tree owns them; deleting them here
        // takes each out of the list while its destructor runs (child_removed() erases the entry).
        while (!_items.empty()) {
            delete _items.back();
        }
    }

    void world_t::add_item(item_t* item) {
        if (item == nullptr) {
            return; // nothing to add
        }
        const bool already_adopted =
            std::find(_items.begin(), _items.end(), item) != _items.end();
        if (already_adopted) {
            return; // already a top-level item of this world: adding twice would draw and hit it twice
        }
        // Adopt from another tree: the old parent must not keep a pointer this call would make
        // inconsistent, so it is detached FIRST (the world hook clears the old world pointer).
        item->set_parent(nullptr);
        // The list index is the drawing order: this item becomes the TOPMOST one.
        _items.push_back(item);
        // Becoming an object child of this world makes the object tree own it; world_t::child_added()
        // stamps the whole subtree with this world. The request channel lives on the top-level item, so
        // every item of the subtree then reaches this world as its host.
        item->set_parent(this);
        item->set_request_receiver(this);
    }

    void world_t::remove_item(item_t* item) {
        if (item == nullptr) {
            return;
        }
        const auto found = std::find(_items.begin(), _items.end(), item);
        if (found == _items.end()) {
            return; // not a top-level item of this world: nothing to remove
        }
        // The session points into the content: clear it while the item is still alive (a focus-lost
        // report must reach it before it leaves).
        clear_session();
        _items.erase(found);
        // Detach: world_t::child_removed() clears the world pointer (and the request channel) of the
        // item and its whole subtree.
        item->set_parent(nullptr);
    }

    void world_t::clear_items() {
        if (_items.empty()) {
            return; // nothing to clear: no session state can point into an empty list
        }
        clear_session();
        // Detaching each item runs world_t::child_removed(), which erases it from the list: the loop
        // therefore walks a list that shrinks under it.
        while (!_items.empty()) {
            _items.front()->set_parent(nullptr);
        }
    }

    std::size_t world_t::item_count() const noexcept {
        return _items.size();
    }

    item_t* world_t::item_at(std::size_t index) const noexcept {
        return index < _items.size() ? _items[index] : nullptr;
    }

    void world_t::child_added(::hwshqtb::metaobject::object_t* child) {
        if (child->is_item()) {
            item_t::assign_world(*static_cast<item_t*>(child), this);
        }
    }

    void world_t::child_removed(::hwshqtb::metaobject::object_t* child) {
        // The entry is erased by ADDRESS: ~object_t() calls this while the object still lives, so the
        // pointer is valid here even though the dynamic type has already degraded to object_t.
        if (const auto found = std::find(_items.begin(), _items.end(), child); found != _items.end()) {
            _items.erase(found);
        }
        // A dying object no longer answers is_item(), and its subtree is going away with it: there is
        // nothing to clear in that case.
        if (child->is_item()) {
            item_t& item = *static_cast<item_t*>(child);
            // The request channel names this world as the host: it must not outlive the item's list
            // membership, or a caller-owned item could send a frame request to a dead world.
            item.set_request_receiver(nullptr);
            item_t::assign_world(item, nullptr);
        }
    }

    bool world_t::dispatch_input(const ::hwshqtb::gui::interaction_t& in) {
        if (item_count() == 0) {
            return false; // no content: there is no tree to route the step into
        }

        // ---- key and text steps: plane-less input for the focus ITEM -----------------------
        // Neither is positional: a key is delivered to the focus item and a text step is the typed
        // text for that same focus item. Delivering the text by hit testing would send typing
        // wherever the pointer happens to be, which is wrong.
        if (in.key != 0 || !in.text_input.empty()) {
            ::hwshqtb::gui::input_t payload;
            payload.key = in.key;
            payload.key_pressed = in.key_pressed;
            payload.key_released = in.key_released;
            payload.text_input = in.text_input;
            payload.modifiers = in.modifiers;
            // 1. The focus ITEM gets the step first — including Tab, which it may consume.
            if (send_input(payload, _focus.data())) {
                return true;
            }
            // 2. Tab is the session's fallback: move the focus only when the focus item did not
            //    consume the step.
            if (in.key_pressed && in.key == ::hwshqtb::gui::interaction_t::tab_key) {
                if (::hwshqtb::gui::has_modifier(in.modifiers, ::hwshqtb::gui::modifier_flag::SHIFT)) {
                    focus_previous();
                }
                else {
                    focus_next();
                }
                return true;
            }
            return false;
        }

        // ---- wheel steps: plane-less input for the item under the pointer ------------------
        // A wheel is a scalar tick delta, not a point: the payload has no position, and WHICH item
        // answers it is this routing decision. The target is the item the pointer is over; before the
        // first pointer step ever arrived the raw step's position is used as the hit test so the very
        // first notch still lands somewhere sensible.
        if (!(in.wheel == ::hwshqtb::gui::point_t{})) {
            ::hwshqtb::gui::input_t payload;
            payload.wheel = in.wheel;
            payload.modifiers = in.modifiers;
            item2d_t* const target = _hovered.data() != nullptr ? _hovered.data() : hit_test(in.mouse);
            return send_input_bubbling(payload, target);
        }

        // ---- pointer steps: device-plane input ---------------------------------------------
        // The delivery cursor wins over the hit test: while a press is held, every step goes to the
        // cursor's target even when the pointer left its rectangle. The cursor is this session's own
        // state (a guarded pointer), so a deleted target simply leaves it null.
        //
        // The hit test still runs while the cursor is set: hover follows the POINTER (where it is),
        // while delivery follows the CURSOR (the item the press was delivered to).
        item2d_t* const hover_target = hit_test(in.mouse);
        item2d_t* const start = _pointer.data() != nullptr ? _pointer.data() : hover_target;

        // A press edge moves the focus BEFORE the delivery below, so the pressed control already sees
        // focused() == true in its own device_event(). Focusing consumes nothing: the same press is
        // still routed (and may bubble) as usual, and a press without a click-focusable target leaves
        // the current focus untouched.
        if (in.mouse_pressed) {
            focus_on_press(hover_target);
        }

        // Hover is a presentation state: the old target is told false before the new one is told
        // true, and only a real change costs a notification. The notification runs BEFORE the current
        // step, so a handler that reads hovered() sees the state of this step's target.
        if (item2d_t* const previous = _hovered.data(); previous != hover_target) {
            if (previous != nullptr) {
                send_hover_event(*previous, false);
            }
            _hovered = hover_target;
            if (hover_target != nullptr) {
                send_hover_event(*hover_target, true);
            }
        }

        if (start == nullptr) {
            return false; // outside every top-level item, and the delivery cursor is empty
        }

        // Qt's implicit grab: the press points this session's delivery cursor at the delivery target,
        // so the following steps reach it wherever the pointer goes. The item stores no pointer state
        // of its own; the release below drops the cursor.
        if (in.mouse_pressed) {
            _pointer = start;
        }

        ::hwshqtb::gui::pointer_t pointer;
        pointer.buttons = in.buttons;
        pointer.button = in.button;
        pointer.pressed = in.mouse_pressed;
        pointer.released = in.mouse_released;
        pointer.modifiers = in.modifiers;
        const bool consumed = send_device(*start, pointer, in.mouse);

        // The grab ends when the LEFT button (the one the item tree routes) is no longer held: the
        // release already updated the step's level, so this is a pure test of the current level.
        const bool left_held = (in.buttons & ::hwshqtb::gui::mouse_button_flag::LEFT)
            != ::hwshqtb::gui::mouse_button_flag::NONE;
        if (in.mouse_released && !left_held) {
            // Pointer ownership belongs to the press, not to a capability an item can ask to keep.
            _pointer.clear();
        }
        return consumed;
    }

    item_t* world_t::focus_item() const {
        return _focus.data();
    }

    void world_t::set_focus(item_t* item, bool focused) {
        item2d_t* const candidate = (item != nullptr && item->is_item2d())
            ? static_cast<item2d_t*>(item)
            : nullptr;
        if (focused && candidate != nullptr) {
            if (!candidate->is_focusable() || !is_in_tree(*candidate)) {
                return; // cannot hold focus (or belongs to another tree): the request changes nothing
            }
            if (_focus.data() == candidate) {
                return; // no change, so no focus_in/focus_out: exactly one pair per real change
            }
            // Record the new cursor FIRST: a handler of the lost-focus event already reads the new
            // focus_item() (that is what lets an inner session mirror the move), while the old item is
            // told it lost the focus BEFORE the new one is told it gained it.
            item2d_t* const previous = _focus.data();
            _focus = candidate;
            if (previous != nullptr) {
                focused_event_t lost{ false };
                (void)::hwshqtb::metaobject::core_application::send_event(previous, &lost);
            }
            focused_event_t gained{ true };
            (void)::hwshqtb::metaobject::core_application::send_event(candidate, &gained);
            return;
        }
        // A clear is honoured only for the item that holds the focus (or for nullptr, which clears
        // whatever holds it): asking from an unfocused item changes nothing.
        if (item == nullptr || _focus.data() == candidate) {
            clear_focus();
        }
    }

    void world_t::focus_next() {
        focus_step(+1);
    }

    void world_t::focus_previous() {
        focus_step(-1);
    }

    item2d_t* world_t::mouse_target() const {
        return _pointer.data();
    }

    void world_t::clear_input_state() {
        // The session ends through the DELIVERY path: the captured target receives one synthetic
        // device step — a release with no button held, outside its own rectangle — so a control
        // clears its pressed appearance without the step becoming a click, and an inner session
        // (an immediate host) gives its delivery cursor back. The step is then the last pointer step
        // of the batch that already ended, exactly like a real release.
        if (item2d_t* const captured = _pointer.data()) {
            _pointer.clear();
            ::hwshqtb::gui::pointer_t release;
            release.released = true;
            const ::hwshqtb::gui::point_t outside =
                captured->map_to_global(::hwshqtb::gui::point_t{ -1, -1 });
            (void)send_device(*captured, release, outside);
        }
        if (item2d_t* const hovered = _hovered.data()) {
            _hovered.clear();
            send_hover_event(*hovered, false);
        }
    }

    void world_t::clear_focus() {
        item2d_t* const previous = _focus.data();
        if (previous == nullptr) {
            return;
        }
        _focus.clear();
        focused_event_t event{ false };
        (void)::hwshqtb::metaobject::core_application::send_event(previous, &event);
    }

    void world_t::clear_session() {
        clear_focus();
        _pointer.clear();
        _hovered.clear();
    }

    void world_t::paint_event(paint_event_t* event) {
        // The pass's painter, clip and damage are in the world's coordinates. A 2D top-level item is
        // painted the way a container paints a child: translate to its world origin, clip to its
        // rectangle and hand it the damage narrowed to that rectangle.
        ::hwshqtb::gui::painter_t& painter = event->painter();
        for (item_t* const item : _items) {
            if (!item->visible()) {
                continue; // a hidden item paints nothing, like any hidden subtree
            }
            if (!item->is_item2d()) {
                // A non-2D item has no world rectangle: it receives the pass unchanged.
                (void)::hwshqtb::metaobject::core_application::send_event(item, event);
                continue;
            }
            item2d_t* const item2d = static_cast<item2d_t*>(item);
            const ::hwshqtb::gui::rect_t geometry = item2d->geometry();
            ::hwshqtb::gui::region_t visible = event->damage();
            visible.intersect(painter.clip_rect());
            visible.intersect(geometry);
            if (visible.is_empty()) {
                continue; // nothing of this item is painted by this pass
            }
            painter.save();
            painter.translate(geometry.top_left());
            painter.set_clip(item2d->rect());
            ::hwshqtb::gui::region_t local =
                visible.translated(-geometry.x(), -geometry.y());
            local.intersect(item2d->rect());
            paint_event_t pass{ painter, std::move(local) };
            (void)::hwshqtb::metaobject::core_application::send_event(item2d, &pass);
            painter.restore();
        }
    }

    item_t* world_t::hit(const ::hwshqtb::gui::ray_t& ray) const {
        // Top-level items are painted in list order, so the LAST one is on top: walk them in reverse.
        // A 2D top-level item's geometry() is its rectangle in the world's coordinates, so the ray is
        // translated into its own coordinates before it is asked.
        for (std::size_t index = _items.size(); index-- > 0;) {
            item_t* const item = _items[index];
            if (!item->visible() || !item->enabled()) {
                continue;
            }
            if (!item->is_item2d()) {
                if (item_t* const deeper = item->hit(ray)) {
                    return deeper;
                }
                continue;
            }
            item2d_t* const item2d = static_cast<item2d_t*>(item);
            const ::hwshqtb::gui::point_t origin = item2d->geometry().top_left();
            const ::hwshqtb::gui::ray_t local_ray =
                ray.translated(::hwshqtb::gui::point_t{ -origin.x(), -origin.y() });
            if (item_t* const deeper = item2d->hit(local_ray)) {
                return deeper; // the deepest item of the topmost content item claims the ray
            }
            if (item2d->rect().contains(local_ray.pixel_origin())) {
                return item2d; // inside it, on no item of it: the item itself owns the point
            }
        }
        // A world is no item: it owns no points, so empty space is a miss, not a hit on the world.
        return nullptr;
    }

    bool world_t::event(::hwshqtb::metaobject::event_t* event) {
        if (event == nullptr) {
            return false;
        }
        switch (event->type()) {
        case ::hwshqtb::metaobject::event_type_enum::UPDATE_REQUEST:
            // A frame is due: an item of the content subtree asked for one through the request
            // receiver it walks up to. The handler owns the preparation (the damage and the frame).
            update_request_event(static_cast<::hwshqtb::metaobject::update_request_event_t*>(event));
            return true;
        case ::hwshqtb::metaobject::event_type_enum::UI_SCROLL:
            scroll_event(static_cast<scroll_event_t*>(event));
            return true;
        case ::hwshqtb::metaobject::event_type_enum::UI_DEVICE:
            // A borrowed window's adapter may dispatch the device event itself: route it through the
            // same landing point, so both input event forms work.
            device_event(static_cast<::hwshqtb::gui::device_event_t*>(event));
            return true;
        case ::hwshqtb::metaobject::event_type_enum::UI_INPUT:
            input_event(static_cast<::hwshqtb::gui::input_event_t*>(event));
            return true;
        case ::hwshqtb::metaobject::event_type_enum::FOCUS_OUT:
            focus_out_event(static_cast<::hwshqtb::gui::focus_out_event_t*>(event));
            return true;
        case ::hwshqtb::metaobject::event_type_enum::LEAVE:
            leave_event(static_cast<::hwshqtb::gui::leave_event_t*>(event));
            return true;
        case ::hwshqtb::metaobject::event_type_enum::RESIZE:
            resize_event(static_cast<::hwshqtb::gui::resize_event_t*>(event));
            return true;
        default:
            break;
        }
        // Everything else is an object-level event (meta calls, timers, custom events).
        return ::hwshqtb::metaobject::object_t::event(event);
    }

    ::hwshqtb::gui::window_t* world_t::window() const noexcept {
        return _window;
    }

    void world_t::set_window(::hwshqtb::gui::window_t* window) noexcept {
        _window = window;
    }

    void world_t::notify_repaint() {
        // A world is FRAME-DRIVEN: the world itself changed something and wants the next frame.
        request_whole_frame();
    }

    void world_t::update_request_event(::hwshqtb::metaobject::update_request_event_t*) {
        // The request is a level, not a payload: a world publishes its whole client area as the damage
        // of every frame it asks for (partial damage is the retained 2D host's optimization).
        request_whole_frame();
    }

    void world_t::focus_out_event(::hwshqtb::gui::focus_out_event_t*) {
        // The pointer session of this window ended with the focus: no later step can clear what the
        // last one set.
        clear_input_state();
    }

    void world_t::leave_event(::hwshqtb::gui::leave_event_t*) {
        // The same end of the same session as a focus loss.
        clear_input_state();
    }

    void world_t::resize_event(::hwshqtb::gui::resize_event_t*) {
        // A world lays out no content: the top-level items keep the geometry the caller gave them, so
        // there is nothing to re-place here. A host whose content follows the window overrides this.
    }

    void world_t::request_whole_frame() {
        if (_window == nullptr) {
            return; // no window: the caller drives the frame (the offscreen contract)
        }
        // A world's whole client area is the damage of every frame it asks for: partial damage is the
        // retained 2D host's optimization, and a world's content changes every frame anyway.
        // Publishing it here is what makes update() schedule a frame that actually draws — window_t
        // paints only the damage it was told about.
        _window->set_pending_damage(::hwshqtb::gui::region_t{ ::hwshqtb::gui::rect_t{
            ::hwshqtb::gui::point_t{},
            ::hwshqtb::gui::extent_t{ _window->size().width(), _window->size().height() } } });
        _window->update();
    }

    void world_t::timer_event(::hwshqtb::metaobject::timer_event_t* event) {
        // One frame of simulation lands here. The world advances nothing itself: a subclass that owns
        // simulation state overrides this and advances it. A frame that changed pixels asks for its own
        // repaint through the tree's update(), so the tick is not a repaint request by itself.
        (void)event;
    }

    void world_t::scroll_event(scroll_event_t* event) {
        if (_window == nullptr) {
            return; // no surface to shift (the offscreen contract: the caller paints)
        }
        // These pixels moved on the device: shift them and schedule the pass that repaints the band
        // the shift uncovered. Areas reach here in window coordinates, which are the top-level items'
        // own coordinates when the caller places them at the window origin (the layout contract of a
        // world that borrows a window).
        (void)_window->scroll(event->area(), event->dx(), event->dy());
        _window->update();
    }

    void world_t::device_event(::hwshqtb::gui::device_event_t* event) {
        if (item_count() == 0) {
            return; // no content: there is no tree to route the step into
        }
        // The pointer position is in a top-level item's coordinates, which are the window's own because
        // the item sits at the window origin — that is what dispatch_input() expects.
        const ::hwshqtb::gui::pointer_t& pointer = event->pointer();
        ::hwshqtb::gui::interaction_t step;
        step.mouse = pointer.position;
        step.buttons = pointer.buttons;
        step.button = pointer.button;
        step.mouse_pressed = pointer.pressed;
        step.mouse_released = pointer.released;
        step.modifiers = pointer.modifiers;
        if (!dispatch_input(step)) {
            // The session consumed nothing, and a world has no interaction surface of its own (it owns
            // no pixels): the accept bit stays false, so the caller sees the step as unhandled.
            return;
        }
        event->accept();
    }

    void world_t::input_event(::hwshqtb::gui::input_event_t* event) {
        if (item_count() == 0) {
            return; // no content: there is no tree to route the step into
        }
        // A plane-less step carries no position: the session picks the target itself (the focus item
        // for keys and text, the item under the pointer for the wheel), so rebuilding the raw package
        // is all this landing point has to do.
        const ::hwshqtb::gui::input_t& input = event->input();
        ::hwshqtb::gui::interaction_t step;
        step.key = input.key;
        step.key_pressed = input.key_pressed;
        step.key_released = input.key_released;
        step.text_input = input.text_input;
        step.wheel = input.wheel;
        step.modifiers = input.modifiers;
        if (!dispatch_input(step)) {
            return; // see device_event(): the world consumes only what the content consumed
        }
        event->accept();
    }

    bool world_t::send_input(const ::hwshqtb::gui::input_t& payload, item2d_t* target) {
        if (target == nullptr) {
            return false; // no focus item, or no item under the pointer
        }
        ::hwshqtb::gui::input_event_t step{ payload };
        (void)::hwshqtb::metaobject::core_application::send_event(target, &step);
        return step.is_accepted();
    }

    bool world_t::send_input_bubbling(const ::hwshqtb::gui::input_t& payload, item2d_t* start) {
        // The item parent chain ends at the top-level item: its parent is the world, which is no 2D
        // item, so the walk stops there without a boundary test.
        for (item2d_t* item = start; item != nullptr; item = detail::parent_item2d_of(*item)) {
            ::hwshqtb::gui::input_event_t step{ payload };
            (void)::hwshqtb::metaobject::core_application::send_event(item, &step);
            if (step.is_accepted()) {
                return true; // first consumer stops the chain
            }
        }
        return false;
    }

    bool world_t::send_device(item2d_t& start, ::hwshqtb::gui::pointer_t pointer,
                              ::hwshqtb::gui::point_t world_point) {
        // The item parent chain ends at the top-level item: its parent is the world, which is no 2D
        // item, so the walk stops there without a boundary test. Every item sees the same world point
        // expressed in its own coordinates.
        for (item2d_t* item = &start; item != nullptr; item = detail::parent_item2d_of(*item)) {
            pointer.position = detail::from_outer(*item, world_point);
            ::hwshqtb::gui::device_event_t step{ pointer };
            (void)::hwshqtb::metaobject::core_application::send_event(item, &step);
            if (step.is_accepted()) {
                return true; // first consumer stops the chain
            }
        }
        return false;
    }

    item2d_t* world_t::hit_test(::hwshqtb::gui::point_t world_point) const {
        // The ONE hit rule: hit() owns the reverse walk, the visibility/enabled filter and the
        // coordinate mapping, so the session's pointer routing cannot disagree with the public hit.
        item_t* const item = hit(::hwshqtb::gui::ray_t::from_point(world_point));
        if (item == nullptr || !item->is_item2d()) {
            return nullptr; // a non-2D hit is not a pointer-delivery target
        }
        return static_cast<item2d_t*>(item);
    }

    bool world_t::is_in_tree(const item_t& item) const {
        // The top-level items are OBJECT children of this world, so the item parent chain stops one
        // step short of it: walk to the topmost ITEM, then ask whether the world is its object parent.
        const item_t* top = &item;
        while (const item_t* const parent = detail::parent_item_of(*top)) {
            top = parent;
        }
        return top->parent() == this;
    }

    void world_t::focus_step(int delta) {
        if (item_count() == 0) {
            return; // no content: nothing can hold the focus
        }
        std::vector<item2d_t*> chain;
        for (item_t* const item : _items) {
            if (item->is_item2d()) {
                collect_focus_chain(*static_cast<item2d_t*>(item), chain);
            }
        }
        if (chain.empty()) {
            set_focus(nullptr); // nothing can hold focus
            return;
        }
        const auto found = std::find(chain.begin(), chain.end(), _focus.data());
        if (found == chain.end()) {
            // No focus yet (or it just stopped being focusable): enter the chain at the matching end.
            set_focus(delta > 0 ? chain.front() : chain.back());
            return;
        }
        const std::size_t count = chain.size();
        const std::size_t index = static_cast<std::size_t>(found - chain.begin());
        const std::size_t next = (delta > 0) ? (index + 1) % count : (index + count - 1) % count;
        set_focus(chain[next]); // wraps; a one-element chain is a no-op (same item, no events)
    }

    void world_t::focus_on_press(item2d_t* target) {
        for (item2d_t* item = target; item != nullptr; item = detail::parent_item2d_of(*item)) {
            if (accepts_click_focus(*item)) {
                item->set_focused(true); // the request side: the nearest world arbitrates
                return;
            }
        }
    }

    void world_t::send_hover_event(item2d_t& item, bool hovered) {
        // The state is widget_t's; the world only says what changed. A non-widget target (an immediate
        // host) has no pixels and handles the event as a no-op.
        hovered_event_t event{ hovered };
        (void)::hwshqtb::metaobject::core_application::send_event(&item, &event);
    }

    META_OBJECT(world_t);
}
