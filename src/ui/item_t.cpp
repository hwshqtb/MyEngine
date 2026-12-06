#include "hwshqtb/ui/item_t.h"

#include "detail/item_navigation.h"
#include "hwshqtb/metaobject/core_application.h"
#include "hwshqtb/ui/world_t.h"

namespace hwshqtb::ui {
    bool item_t::event(::hwshqtb::metaobject::event_t* event) {
        if (event == nullptr) {
            return false;
        }
        switch (event->type()) {
            case ::hwshqtb::metaobject::event_type_enum::PAINT:
                paint_event(static_cast<paint_event_t*>(event));
                break;
            case ::hwshqtb::metaobject::event_type_enum::UI_FOCUSED:
                focused_event(static_cast<focused_event_t*>(event));
                break;
            case ::hwshqtb::metaobject::event_type_enum::UI_VISIBLE:
                visible_event(static_cast<visible_event_t*>(event));
                break;
            case ::hwshqtb::metaobject::event_type_enum::UI_ENABLED:
                enabled_event(static_cast<enabled_event_t*>(event));
                break;
            case ::hwshqtb::metaobject::event_type_enum::UI_DEVICE:
                // The pointer step's event form: the handler answers through the event's own accept
                // bit, which is why this branch neither touches event_t::accept() nor converts a
                // return value.
                device_event(static_cast<::hwshqtb::gui::device_event_t*>(event));
                return true;
            case ::hwshqtb::metaobject::event_type_enum::UI_INPUT:
                // The plane-less step's event form: same accept-bit contract as UI_DEVICE.
                input_event(static_cast<::hwshqtb::gui::input_event_t*>(event));
                return true;
            default:
                return ::hwshqtb::metaobject::object_t::event(event);
        }
        event->accept();
        return true;
    }

    item_t* item_t::hit(const ::hwshqtb::gui::ray_t&) const {
        return nullptr; // an item that owns no points is not hit-testable
    }

    const item_placement_t& item_t::placement() const noexcept {
        // One shared instance: an item that is not placed by anything has no coordinates to report.
        static const item_placement_t unplaced;
        return unplaced;
    }

    bool item_t::device(const ::hwshqtb::gui::pointer_t& pointer) {
        ::hwshqtb::gui::device_event_t step{ pointer };
        (void)::hwshqtb::metaobject::core_application::send_event(this, &step);
        return step.is_accepted();
    }

    bool item_t::input(const ::hwshqtb::gui::input_t& input) {
        ::hwshqtb::gui::input_event_t step{ input };
        (void)::hwshqtb::metaobject::core_application::send_event(this, &step);
        return step.is_accepted();
    }

    void item_t::device_event(::hwshqtb::gui::device_event_t*) {
        // Default: a non-interactive item consumes nothing.
    }

    void item_t::input_event(::hwshqtb::gui::input_event_t*) {
        // Default: a non-interactive item consumes nothing.
    }

    bool item_t::visible() const noexcept {
        return _visible;
    }

    void item_t::set_visible(bool visible) {
        if (_visible == visible) {
            return; // not a real change: no event, no signal, no repaint
        }
        _visible = visible;
        visible_event_t event{ visible };
        (void)::hwshqtb::metaobject::core_application::send_event(this, &event); // the item's reaction
        visible_changed(visible);                                                // the observers'
        notify_repaint();
        // An item that stopped being focusable must not keep the focus: the request is harmless for an
        // item that does not hold it (the world no-ops).
        if (!is_focusable()) {
            set_focused(false);
        }
    }

    bool item_t::enabled() const noexcept {
        return _enabled;
    }

    void item_t::set_enabled(bool enabled) {
        if (_enabled == enabled) {
            return; // not a real change: no event, no signal, no repaint
        }
        _enabled = enabled;
        enabled_event_t event{ enabled };
        (void)::hwshqtb::metaobject::core_application::send_event(this, &event);
        enabled_changed(enabled);
        notify_repaint();
        // A disabled item cannot hold the focus (same rule as set_visible()).
        if (!is_focusable()) {
            set_focused(false);
        }
    }

    ::hwshqtb::gui::point_t item_t::map_to_global(::hwshqtb::gui::point_t point) const {
        return point; // not placed: an item that contributes no coordinate leaves the point alone
    }

    ::hwshqtb::gui::point_t item_t::map_from_global(::hwshqtb::gui::point_t point) const {
        return point; // the inverse of the identity: nothing to subtract
    }

    void item_t::set_request_receiver(::hwshqtb::metaobject::object_t* receiver) noexcept {
        // Set on the ROOT: walk up so a caller holding any item configures the whole tree.
        item_t* root = this;
        while (item_t* const parent = detail::parent_item_of(*root)) {
            root = parent;
        }
        root->_request_receiver = receiver;
    }

    ::hwshqtb::metaobject::object_t* item_t::request_receiver() const noexcept {
        const item_t* current = this;
        for (;;) {
            if (current->_request_receiver != nullptr) {
                return current->_request_receiver;
            }
            const item_t* const parent = detail::parent_item_of(*current);
            if (parent == nullptr) {
                return nullptr;
            }
            current = parent;
        }
    }

    std::size_t item_t::item_count() const {
        std::size_t count = 0;
        for (const ::hwshqtb::metaobject::object_t* child : children()) {
            if (child->is_item()) {
                ++count;
            }
        }
        return count;
    }

    item_t* item_t::item_at_index(std::size_t index) const {
        std::size_t current = 0;
        for (::hwshqtb::metaobject::object_t* child : children()) {
            if (!child->is_item()) {
                continue;
            }
            if (current == index) {
                return static_cast<item_t*>(child);
            }
            ++current;
        }
        return nullptr;
    }

    void item_t::child_added(::hwshqtb::metaobject::object_t* child) {
        if (child->is_item()) {
            assign_world(*static_cast<item_t*>(child), world());
        }
    }

    void item_t::child_removed(::hwshqtb::metaobject::object_t* child) {
        // A child that is already in ~object_t() answers is_item() with false (the dynamic type has
        // degraded to object_t), and the subtree under it is going away with it: nothing to clear.
        if (child->is_item()) {
            assign_world(*static_cast<item_t*>(child), nullptr);
        }
    }

    void item_t::assign_world(item_t& item, world_t* world) noexcept {
        item._world = world;
        for (::hwshqtb::metaobject::object_t* child : item.children()) {
            if (child->is_item()) {
                assign_world(*static_cast<item_t*>(child), world);
            }
        }
    }

    world_t* item_t::world() const noexcept {
        return _world;
    }

    bool item_t::is_visible_in_window() const {
        for (const item_t* item = this; item != nullptr; item = detail::parent_item_of(*item)) {
            if (!item->visible()) {
                return false;
            }
        }
        return true;
    }

    void item_t::set_focus_policy(focus_policy_enum policy) {
        if (_focus_policy == policy) {
            return;
        }
        _focus_policy = policy;
        focus_policy_changed(policy); // the property notification: any observer sees the new policy
        // An item that can no longer hold the focus must not keep it. The request is unconditional:
        // the world validates it against its own cursor and reports the lost focus only when this item
        // really held it.
        if (!is_focusable()) {
            set_focused(false);
        }
    }

    focus_policy_enum item_t::focus_policy() const {
        return _focus_policy;
    }

    bool item_t::is_focusable() const {
        // "visible" means visible IN THE WINDOW: an item under a hidden ancestor is not focusable even
        // though its own flag is still true.
        return _focus_policy != focus_policy_enum::NO_FOCUS && enabled() && is_visible_in_window();
    }

    void item_t::set_focused(bool focused) {
        // The world this item belongs to is the ONE focus authority: this is the request side, so the
        // item only asks. An item that belongs to no world has nobody to hold the focus and the call
        // is a documented no-op.
        world_t* const authority = world();
        if (authority != nullptr) {
            authority->set_focus(this, focused);
        }
    }

    void item_t::focused_event(focused_event_t*) {
        // Default: nothing. The state (the visual copy a widget paints) lives on widget_t; this hook
        // stays on the item layer because a focus station need not be a widget. ui::im_host_t, an
        // item2d_t, overrides it to clear its inner focus when the outer one is lost.
    }

    void item_t::paint_event(paint_event_t*) {
        // Default: nothing. An item without pixels of its own has nothing to draw.
    }

    void item_t::notify_repaint() {
        // Default: nothing. An item that is not a widget owns no pixels, so "needs a repaint" has no
        // meaning for it; widget_t overrides this to record the damage and ask the host for a frame.
    }

    void item_t::visible_event(visible_event_t*) {
        // Default: nothing. widget_t asks its host for a frame here; the setter already recorded the
        // item-level damage and emitted the signal.
    }

    void item_t::enabled_event(enabled_event_t*) {
        // Default: nothing (see visible_event()).
    }

    META_OBJECT(item_t);
}
