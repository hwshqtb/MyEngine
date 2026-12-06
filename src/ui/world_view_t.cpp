/// @file world_view_t.cpp
/// @brief world_view_t: the clipped/translated paint of the presented world and the
///        coordinate-mapped forwarding of the outer input steps (see world_view_t.h).

#include "hwshqtb/ui/world_view_t.h"

#include <utility>

#include "hwshqtb/gui/painter_t.h"
#include "hwshqtb/gui/region_t.h"
#include "hwshqtb/gui/window_event_t.h"
#include "hwshqtb/metaobject/core_application.h"
#include "hwshqtb/ui/ui_event_t.h"
#include "hwshqtb/ui/world_t.h"

namespace hwshqtb::ui {
    world_view_t::world_view_t() = default;

    world_view_t::world_view_t(world_t* presented):
        _presented(presented) { }

    world_t* world_view_t::presented_world() const noexcept {
        return _presented.data();
    }

    void world_view_t::set_presented_world(world_t* presented) {
        _presented = presented;
    }

    item2d_t* world_view_t::hit(const ::hwshqtb::gui::ray_t& ray) const {
        // A leaf: the presented world's items are not part of this tree, so the view itself owns every
        // point of its rectangle and nothing deeper can be reached from the outer tree.
        return rect().contains(ray.pixel_origin()) ? const_cast<world_view_t*>(this) : nullptr;
    }

    void world_view_t::paint_event(paint_event_t* event) {
        world_t* const presented = _presented.data();
        if (presented == nullptr) {
            return; // nothing to present
        }
        // The pass is already in this item's coordinates (the parent translated and clipped it to
        // this item), and this item's origin is the presented world's origin: forward it unchanged.
        presented->paint_event(event);
    }

    void world_view_t::device_event(::hwshqtb::gui::device_event_t* event) {
        world_t* const presented = _presented.data();
        if (presented == nullptr) {
            return; // nothing to forward to
        }
        if (!rect().contains(event->pointer().position)) {
            return; // outside the view: the view owns no point there
        }
        ::hwshqtb::gui::device_event_t presented_step{ event->pointer() };
        (void)::hwshqtb::metaobject::core_application::send_event(presented, &presented_step);
        if (presented_step.is_accepted()) {
            event->accept(); // the presented world consumed it: the outer session sees the step as used
        }
    }

    void world_view_t::input_event(::hwshqtb::gui::input_event_t* event) {
        world_t* const presented = _presented.data();
        if (presented == nullptr) {
            return; // nothing to forward to
        }
        world_t* const owner = world();
        if (owner == nullptr || owner->focus_item() != this) {
            return; // the outer focus is elsewhere: keys and text belong to that focus, not here
        }
        ::hwshqtb::gui::input_event_t presented_step{ event->input() };
        (void)::hwshqtb::metaobject::core_application::send_event(presented, &presented_step);
        if (presented_step.is_accepted()) {
            event->accept(); // the presented world consumed it: the outer session sees the step as used
        }
    }

    META_OBJECT(world_view_t);
}
