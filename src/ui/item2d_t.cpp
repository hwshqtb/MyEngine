/// @file item2d_t.cpp
/// @brief item2d_t: the rectangle placement and the geometry accessors.

#include "hwshqtb/ui/item2d_t.h"

#include <utility>

#include "detail/coordinate_mapping.h"
#include "detail/item_navigation.h"
#include "hwshqtb/gui/painter_t.h"
#include "hwshqtb/metaobject/core_application.h"
#include "hwshqtb/ui/widget_t.h"

namespace hwshqtb::ui {
    namespace {
        /// @brief @p size with every negative component replaced by 0.
        ::hwshqtb::gui::extent_t non_negative(::hwshqtb::gui::extent_t size) {
            if (size.width() < 0) {
                size.set_width(0);
            }
            if (size.height() < 0) {
                size.set_height(0);
            }
            return size;
        }
    }

    const item2d_placement_t& item2d_t::placement() const noexcept {
        return _placement;
    }

    ::hwshqtb::gui::rect_t item2d_t::geometry() const noexcept {
        return _placement.geometry;
    }

    void item2d_t::set_geometry(::hwshqtb::gui::rect_t rect) {
        if (_placement.geometry == rect) {
            return; // not a real change: no signal, no event, no damage
        }
        const ::hwshqtb::gui::rect_t old_geometry = _placement.geometry;
        _placement.geometry = rect;
        // The state's signal first (the property notification every observer gets), then the event
        // (this item's own reaction). The event runs before the repaint request: a container lays its
        // children out in its handler, so their own damage is recorded before this item asks for the
        // frame that paints them.
        geometry_changed(_placement.geometry);
        geometry_event_t geometry_event{ old_geometry, rect };
        (void)::hwshqtb::metaobject::core_application::send_event(this, &geometry_event);
        notify_repaint();
    }

    ::hwshqtb::gui::rect_t item2d_t::rect() const noexcept {
        const ::hwshqtb::gui::rect_t item_geometry = geometry();
        return ::hwshqtb::gui::rect_t{
            ::hwshqtb::gui::point_t{},
            ::hwshqtb::gui::extent_t{ item_geometry.width(), item_geometry.height() },
        };
    }

    ::hwshqtb::gui::extent_t item2d_t::size_hint() const {
        return ::hwshqtb::gui::extent_t{}; // an item with no content claims no space of its own
    }

    ::hwshqtb::gui::extent_t item2d_t::minimum_size_hint() const {
        return ::hwshqtb::gui::extent_t{}; // ... and has no smaller usable size either
    }

    bool item2d_t::opaque() const noexcept {
        return _opaque;
    }

    size_policy_enum item2d_t::horizontal_policy() const {
        return _horizontal_policy;
    }

    size_policy_enum item2d_t::vertical_policy() const {
        return _vertical_policy;
    }

    void item2d_t::set_horizontal_policy(size_policy_enum policy) {
        if (_horizontal_policy == policy) {
            return; // not a real change: no signal
        }
        _horizontal_policy = policy;
        horizontal_policy_changed(policy);
    }

    void item2d_t::set_vertical_policy(size_policy_enum policy) {
        if (_vertical_policy == policy) {
            return; // not a real change: no signal
        }
        _vertical_policy = policy;
        vertical_policy_changed(policy);
    }

    void item2d_t::set_size_policy(size_policy_enum horizontal, size_policy_enum vertical) {
        // A convenience call that writes TWO properties at once: each axis goes through its own write
        // end, so each notifier fires only when that axis really changed.
        set_horizontal_policy(horizontal);
        set_vertical_policy(vertical);
    }

    int item2d_t::stretch() const {
        return _stretch;
    }

    void item2d_t::set_stretch(int stretch) {
        const int weight = stretch > 0 ? stretch : 0; // a negative weight is the same as 0
        if (_stretch == weight) {
            return; // not a real change: no signal
        }
        _stretch = weight;
        stretch_changed(weight);
    }

    void item2d_t::set_alignment(alignment_t alignment) {
        // A plain store, like Qt's QLayoutItem::setAlignment() (qtbase/src/widgets/kernel/
        // qlayoutitem.cpp assigns the word): the bits are resolved when a layout places the item, so
        // there is nothing to validate or to reject here and no geometry changes by itself.
        _alignment = alignment;
    }

    alignment_t item2d_t::alignment() const noexcept {
        return _alignment;
    }

    ::hwshqtb::gui::extent_t item2d_t::minimum_size() const noexcept {
        return _minimum_size;
    }

    ::hwshqtb::gui::extent_t item2d_t::maximum_size() const noexcept {
        return _maximum_size;
    }

    void item2d_t::set_minimum_size(::hwshqtb::gui::extent_t size) {
        const ::hwshqtb::gui::extent_t minimum = non_negative(size);
        ::hwshqtb::gui::extent_t maximum = _maximum_size;
        // The invariant minimum <= maximum: a minimum above the maximum raises the maximum to it.
        if (maximum.width() < minimum.width()) {
            maximum.set_width(minimum.width());
        }
        if (maximum.height() < minimum.height()) {
            maximum.set_height(minimum.height());
        }
        if (_minimum_size == minimum && _maximum_size == maximum) {
            return; // the same constraint: a no-op requests no re-layout/repaint
        }
        _minimum_size = minimum;
        _maximum_size = maximum;
        // The property notification first (every observer sees the new bound), then this item's own
        // reaction, then the repaint request: the order every state setter of the layer follows.
        minimum_size_changed(minimum);
        update_geometry(); // the parent layout re-applies this item's place
        notify_repaint(); // the item layer's repaint request: this item and every item ancestor
    }

    void item2d_t::set_maximum_size(::hwshqtb::gui::extent_t size) {
        const ::hwshqtb::gui::extent_t maximum = non_negative(size);
        ::hwshqtb::gui::extent_t minimum = _minimum_size;
        // The invariant minimum <= maximum: a maximum below the minimum lowers the minimum to it.
        if (minimum.width() > maximum.width()) {
            minimum.set_width(maximum.width());
        }
        if (minimum.height() > maximum.height()) {
            minimum.set_height(maximum.height());
        }
        if (_minimum_size == minimum && _maximum_size == maximum) {
            return; // the same constraint: a no-op requests no re-layout/repaint
        }
        _minimum_size = minimum;
        _maximum_size = maximum;
        // The property notification first (every observer sees the new bound), then this item's own
        // reaction, then the repaint request: the order every state setter of the layer follows.
        maximum_size_changed(maximum);
        update_geometry(); // the parent layout re-applies this item's place
        notify_repaint(); // the item layer's repaint request: this item and every item ancestor
    }

    void item2d_t::set_fixed_size(::hwshqtb::gui::extent_t size) {
        // A fixed size is the pair of hard constraints, in this order: the minimum may raise the
        // maximum, and the maximum then pins it, so both axes end at `size`.
        set_minimum_size(size);
        set_maximum_size(size);
    }

    void item2d_t::set_minimum_width(int width) {
        ::hwshqtb::gui::extent_t minimum = _minimum_size;
        minimum.set_width(width);
        set_minimum_size(minimum);
    }

    void item2d_t::set_minimum_height(int height) {
        ::hwshqtb::gui::extent_t minimum = _minimum_size;
        minimum.set_height(height);
        set_minimum_size(minimum);
    }

    void item2d_t::set_maximum_width(int width) {
        ::hwshqtb::gui::extent_t maximum = _maximum_size;
        maximum.set_width(width);
        set_maximum_size(maximum);
    }

    void item2d_t::set_maximum_height(int height) {
        ::hwshqtb::gui::extent_t maximum = _maximum_size;
        maximum.set_height(height);
        set_maximum_size(maximum);
    }

    void item2d_t::set_fixed_width(int width) {
        set_minimum_width(width);
        set_maximum_width(width);
    }

    void item2d_t::set_fixed_height(int height) {
        set_minimum_height(height);
        set_maximum_height(height);
    }

    bool item2d_t::has_fixed_size() const noexcept {
        // Both axes pinned at the same non-empty size. One pinned axis is not a fixed size, and an
        // empty size is "no constraint" (the setters clamp negatives to 0, so empty means zero too).
        return !_minimum_size.isEmpty() && _minimum_size == _maximum_size;
    }

    ::hwshqtb::gui::extent_t item2d_t::fixed_size() const noexcept {
        return has_fixed_size() ? _minimum_size : ::hwshqtb::gui::extent_t{};
    }

    ::hwshqtb::gui::extent_t item2d_t::effective_size_hint() const {
        // The opinion first (Qt's QWidgetItem::sizeHint): size_hint raised to minimum_size_hint.
        ::hwshqtb::gui::extent_t hint = size_hint();
        const ::hwshqtb::gui::extent_t minimum_hint = minimum_size_hint();
        if (hint.width() < minimum_hint.width()) {
            hint.set_width(minimum_hint.width());
        }
        if (hint.height() < minimum_hint.height()) {
            hint.set_height(minimum_hint.height());
        }
        // Then clamp it into the hard constraints [minimum_size, maximum_size].
        if (hint.width() < _minimum_size.width()) {
            hint.set_width(_minimum_size.width());
        }
        if (hint.height() < _minimum_size.height()) {
            hint.set_height(_minimum_size.height());
        }
        if (hint.width() > _maximum_size.width()) {
            hint.set_width(_maximum_size.width());
        }
        if (hint.height() > _maximum_size.height()) {
            hint.set_height(_maximum_size.height());
        }
        return hint;
    }

    ::hwshqtb::gui::extent_t item2d_t::effective_minimum_size() const {
        // Per axis, Qt's qSmartMinSize decides the floor by whether the policy carries the shrink
        // flag. FIXED has none, so it does not shrink at all and its floor is max(size_hint,
        // minimum_size_hint); PREFERRED and EXPANDING shrink to minimum_size_hint. The hard
        // constraints then clamp the result into [minimum_size, maximum_size].
        ::hwshqtb::gui::extent_t floor = minimum_size_hint();
        if (_horizontal_policy == size_policy_enum::FIXED
            || _vertical_policy == size_policy_enum::FIXED) {
            const ::hwshqtb::gui::extent_t hint = size_hint();
            if (_horizontal_policy == size_policy_enum::FIXED && hint.width() > floor.width()) {
                floor.set_width(hint.width());
            }
            if (_vertical_policy == size_policy_enum::FIXED && hint.height() > floor.height()) {
                floor.set_height(hint.height());
            }
        }
        if (floor.width() < _minimum_size.width()) {
            floor.set_width(_minimum_size.width());
        }
        if (floor.height() < _minimum_size.height()) {
            floor.set_height(_minimum_size.height());
        }
        if (floor.width() > _maximum_size.width()) {
            floor.set_width(_maximum_size.width());
        }
        if (floor.height() > _maximum_size.height()) {
            floor.set_height(_maximum_size.height());
        }
        return floor;
    }

    ::hwshqtb::gui::extent_t item2d_t::effective_maximum_size() const {
        return _maximum_size;
    }

    void item2d_t::set_opaque(bool opaque) {
        if (_opaque == opaque) {
            return; // not a real change: no signal
        }
        _opaque = opaque;
        opaque_changed(opaque);
    }

    ::hwshqtb::gui::rect_t item2d_t::items_rect(const item2d_t& child) const {
        (void)child; // the default clip does not depend on which child is asked about
        return rect();
    }

    bool item2d_t::event(::hwshqtb::metaobject::event_t* event) {
        if (event == nullptr) {
            return false;
        }
        switch (event->type()) {
            case ::hwshqtb::metaobject::event_type_enum::UI_GEOMETRY:
                geometry_event(static_cast<geometry_event_t*>(event));
                break;
            default:
                return item_t::event(event);
        }
        event->accept();
        return true;
    }

    void item2d_t::update_geometry() {
        // The parent's layout owns this item's place, so a changed size requirement reaches exactly
        // one destination: the parent widget re-applies its layout now instead of on the next resize.
        ::hwshqtb::metaobject::object_t* const parent_object = parent();
        if (parent_object == nullptr || !parent_object->is_widget()) {
            return; // no parent layout to invalidate
        }
        static_cast<widget_t*>(parent_object)->relayout();
    }

    void item2d_t::geometry_event(geometry_event_t*) {
        // Default: nothing. set_geometry() already stored the rectangle and will request the repaint;
        // only a subclass with work of its own (a container re-laying its children out) reacts here.
    }

    ::hwshqtb::gui::point_t item2d_t::map_to_global(::hwshqtb::gui::point_t point) const {
        return detail::to_outer(*this, point);
    }

    ::hwshqtb::gui::point_t item2d_t::map_from_global(::hwshqtb::gui::point_t point) const {
        return detail::from_outer(*this, point);
    }

    item2d_t* item2d_t::hit(const ::hwshqtb::gui::ray_t&) const {
        return nullptr; // an item that owns no points is not hit-testable
    }

    void paint_tree(item2d_t& root, ::hwshqtb::gui::painter_t& painter,
                    const ::hwshqtb::gui::region_t& damage) {
        if (!root.visible()) {
            return; // hidden: neither the root nor its subtree is painted, so the damage stays
        }
        // The painter arrives at the PARENT's origin, so both its clip and the incoming damage are in
        // the parent's coordinates. Narrowing the damage by the clip and by the root's rectangle gives
        // the part of the root this pass really paints; a subtree the damage does not touch is left
        // alone entirely.
        ::hwshqtb::gui::region_t visible = damage;
        visible.intersect(painter.clip_rect());
        visible.intersect(root.geometry());
        if (visible.is_empty()) {
            return;
        }
        painter.save();
        painter.translate(root.geometry().top_left());
        painter.set_clip(root.rect());
        const ::hwshqtb::gui::point_t origin = root.geometry().top_left();
        // Into the root's own coordinates (the same translation the painter just received), then
        // narrowed by the rectangle: that local remainder is what the paint event draws.
        ::hwshqtb::gui::region_t local = visible.translated(-origin.x(), -origin.y());
        local.intersect(root.rect());
        paint_event_t pass{ painter, std::move(local) };
        (void)::hwshqtb::metaobject::core_application::send_event(&root, &pass);
        painter.restore();
    }

    META_OBJECT(item2d_t);
}
