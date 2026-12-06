#include "hwshqtb/ui/widget_t.h"

#include "hwshqtb/gui/painter_t.h"
#include "hwshqtb/metaobject/core_application.h"
#include "hwshqtb/ui/layout_t.h"
#include "hwshqtb/ui/ui_event_t.h"

#include <cstddef>
#include <functional>
#include <span>
#include <utility>
#include <vector>

namespace hwshqtb::ui {
    widget_t::widget_t(widget_t* parent) {
        // The visual parent is a widget (the object-level parent is the same node): one tree.
        if (parent != nullptr) {
            set_parent(parent);
        }
    }

    widget_t::~widget_t() {
        delete _layout; // the widget owns its layout; ~object_t later deletes the children
        _layout = nullptr;
    }

    bool widget_t::hovered() const noexcept {
        return _hovered;
    }

    void widget_t::set_hovered(bool hovered) {
        if (hovered && (!enabled() || !is_visible_in_window())) {
            hovered = false; // a disabled or not-in-window widget never enters hover
        }
        if (_hovered == hovered) {
            return; // not a real change: no signal, no repaint
        }
        _hovered = hovered;
        hovered_changed(hovered); // the property notification: any observer sees the new state
        notify_repaint();         // and the pixels follow
    }

    bool widget_t::focused() const noexcept {
        return _focused;
    }

    void widget_t::apply_focused(bool focused) {
        if (_focused == focused) {
            return; // exactly one signal and one repaint per real change
        }
        _focused = focused;
        focused_changed(focused); // the property notification: any observer sees the new state
        notify_repaint();         // the focus ring follows the state
    }

    void widget_t::geometry_event(geometry_event_t*) {
        // The layout reads the rectangle the item already stored, so the event payload is not needed.
        // Lay the children out into the new client rect first, then request the repaint: the children
        // have already asked for their own repaints through their set_geometry() calls.
        relayout();
    }

    ::hwshqtb::gui::point_t widget_t::pos() const {
        return geometry().top_left();
    }

    ::hwshqtb::gui::extent_t widget_t::size() const {
        const ::hwshqtb::gui::rect_t bounds = geometry();
        return ::hwshqtb::gui::extent_t{ bounds.width(), bounds.height() };
    }

    ::hwshqtb::gui::extent_t widget_t::size_hint() const {
        if (_layout != nullptr) {
            return _layout->size_hint(); // the container's opinion: derived from its item children
        }
        return ::hwshqtb::gui::extent_t{}; // no opinion
    }

    ::hwshqtb::gui::extent_t widget_t::minimum_size_hint() const {
        if (_layout != nullptr) {
            return _layout->minimum_size(); // the container's floor: derived from its item children
        }
        return ::hwshqtb::gui::extent_t{};
    }

    void widget_t::set_layout(layout_t* layout) {
        if (_layout == layout) {
            return; // installing the pointer we already own must not delete it
        }
        delete _layout;
        _layout = layout;
        if (_layout != nullptr) {
            _layout->_parent = this; // the owner link size_hint() walks (friend of layout_t)
        }
        relayout();
    }

    layout_t* widget_t::layout() const {
        return _layout;
    }

    void widget_t::relayout() {
        if (_layout != nullptr) {
            // The parent's client rect is its own rect(): origin at the parent's top-left.
            _layout->apply(*this, rect());
        }
    }

    void widget_t::child_added(::hwshqtb::metaobject::object_t* child) {
        item_t::child_added(child); // the item layer stamps the adopted subtree with this world
        if (child->is_item()) {
            relayout();
        }
    }

    void widget_t::child_removed(::hwshqtb::metaobject::object_t* child) {
        // Called from ~object_t() of the child as well, where its dynamic type is already object_t:
        // is_widget() is false even for a dying widget, so a check would miss the relayout that
        // matters most. A plain object_t child only costs one harmless extra pass. The item layer's
        // hook clears the world pointer of the released subtree and is skipped there for the same
        // reason.
        (void)child;
        item_t::child_removed(child);
        relayout();
    }

    widget_t* widget_t::parent_widget() const {
        ::hwshqtb::metaobject::object_t* const parent_object = parent();
        if (parent_object == nullptr || !parent_object->is_widget()) {
            return nullptr;
        }
        return static_cast<widget_t*>(parent_object);
    }

    item2d_t* widget_t::hit(const ::hwshqtb::gui::ray_t& ray) const {
        const ::hwshqtb::gui::point_t local = ray.pixel_origin();
        // A child that sticks out of this widget is clipped when it is painted, so it is not a hit
        // either: outside the parent nothing here owns the point.
        if (!rect().contains(local)) {
            return nullptr;
        }
        const std::span<::hwshqtb::metaobject::object_t* const> child_objects = children();
        for (auto it = child_objects.rbegin(); it != child_objects.rend(); ++it) {
            ::hwshqtb::metaobject::object_t* const child_object = *it;
            if (!child_object->is_item()
                || !static_cast<item_t*>(child_object)->is_item2d()) {
                continue;
            }
            item2d_t* const child = static_cast<item2d_t*>(child_object);
            // Reverse order: the child added last is painted last, i.e. it is on top and wins.
            if (!child->visible() || !child->enabled()) {
                continue;
            }
            const ::hwshqtb::gui::point_t offset = child->geometry().top_left();
            const ::hwshqtb::gui::point_t child_local = local - offset;
            if (!child->rect().contains(child_local)) {
                continue;
            }
            // The container's clip: what items_rect() cuts away is not painted, so it must not be hit
            // either. A scrolled content is far larger than the viewport it is shown through, and
            // without this gate the content would win every press over the scroll bars beside it.
            if (!items_rect(*child).intersected(child->geometry()).contains(local)) {
                continue;
            }
            // Deepest visible item wins (a click on a nested control reaches that control).
            const ::hwshqtb::gui::ray_t child_ray =
                ray.translated(::hwshqtb::gui::point_t{ -offset.x(), -offset.y() });
            if (item2d_t* const deeper = child->hit(child_ray); deeper != nullptr) {
                return deeper;
            }
            return child;
        }
        return nullptr;
    }

    const item_t* widget_t::paint_skip() const noexcept {
        return nullptr; // the framework paints every item child by default
    }

    bool widget_t::event(::hwshqtb::metaobject::event_t* event) {
        if (event != nullptr) {
            switch (event->type()) {
            case ::hwshqtb::metaobject::event_type_enum::PAINT: {
                auto* const pass = static_cast<paint_event_t*>(event);
                paint_event(pass);                                 // this widget's OWN pixels
                paint_item_children(pass->painter(), pass->damage(), paint_skip()); // then its item children
                clear_damage(); // the frame painted this widget: its record is consumed
                return true;
            }
            case ::hwshqtb::metaobject::event_type_enum::UI_HOVERED:
                // Hover is a widget state, so its event type is dispatched here and nowhere else.
                hovered_event(static_cast<hovered_event_t*>(event));
                event->accept();
                return true;
            default:
                break;
            }
        }
        // UI_FOCUSED stays with item_t::event(), whose focused_event() hook this widget overrides:
        // one dispatch for that type, with the state write one level down.
        return item2d_t::event(event);
    }

    void widget_t::send_paint(item2d_t& child, ::hwshqtb::gui::painter_t& painter,
                              const ::hwshqtb::gui::region_t& visible) {
        if (visible.is_empty()) {
            return;
        }
        // The painter arrives at THIS widget's origin, so both its clip and @p visible are in this
        // widget's coordinates; the child's geometry is in them too. Narrowing the clip to the part
        // this pass paints and then translating to the child's origin is what the child's paint event
        // expects — and the ONE place the coordinate change lives for the children.
        const ::hwshqtb::gui::point_t origin = child.geometry().top_left();
        painter.save();
        painter.set_clip(visible.bounds());
        painter.translate(origin);
        painter.set_clip(child.rect());
        ::hwshqtb::gui::region_t local = visible.translated(-origin.x(), -origin.y());
        local.intersect(child.rect());
        paint_event_t pass{ painter, std::move(local) };
        (void)::hwshqtb::metaobject::core_application::send_event(&child, &pass);
        painter.restore();
    }

    void widget_t::paint_event(paint_event_t*) {
        // The pixels of this widget itself: nothing by default. An item whose pixels are produced
        // elsewhere (a container that only arranges children, a spacer) has nothing to draw. The item
        // children are painted by the PAINT branch of event() AFTER this returns, exactly like Qt's
        // drawWidget().
    }

    void widget_t::paint_item_children(::hwshqtb::gui::painter_t& painter,
                                       const ::hwshqtb::gui::region_t& damage, const item_t* skip) {
        // The painter is translated to this widget, so its clip is in this widget's coordinates and so
        // is every child's geometry: the occlusion arithmetic needs no coordinate change at all.
        const ::hwshqtb::gui::rect_t clip = painter.clip_rect();
        if (clip.isEmpty() || damage.is_empty()) {
            return;
        }

        struct child_t {
            item2d_t* item = nullptr;            ///< The child to paint.
            ::hwshqtb::gui::rect_t rect{};       ///< Its rectangle in this widget's coordinates.
            ::hwshqtb::gui::region_t visible{};  ///< The part of @p rect the frame paints and no
                                                 ///< opaque sibling above covers.
        };
        std::vector<child_t> ordered;
        ordered.reserve(item_count());
        bool any_opaque = false;
        for (::hwshqtb::metaobject::object_t* const child_object : children()) {
            if (!child_object->is_item()
                || !static_cast<item_t*>(child_object)->is_item2d()) {
                continue; // a plain object_t child is not part of the item tree
            }
            item2d_t* const child = static_cast<item2d_t*>(child_object);
            if (child == skip) {
                continue;
            }
            child_t entry;
            entry.item = child;
            // The part of the child this container shows: its rectangle narrowed by the container's
            // clip (items_rect()). For the default clip that is the rectangle itself, so nothing
            // changes; a container that shows an oversized child through a window (a scroll area's
            // content) paints it — and culls it — only where the window is. hit() asks the same
            // question, which is what keeps the painted pixels and the owned points identical.
            entry.rect = items_rect(*child).intersected(child->geometry());
            if (!child->visible() || entry.rect.isEmpty() || entry.rect.intersected(clip).isEmpty()) {
                continue; // not painted, so it neither needs a region nor hides anything
            }
            // The frame only has to paint the part of that area the incoming damage covers.
            entry.visible = damage;
            entry.visible.intersect(entry.rect);
            if (entry.visible.is_empty()) {
                continue; // nothing of this child is damaged: no pass, no paint event
            }
            any_opaque = any_opaque || child->opaque();
            ordered.push_back(entry);
        }
        if (ordered.empty()) {
            return;
        }

        if (!any_opaque) {
            // Nothing hides anything: every child paints its own visible part, and send_paint() clips
            // the pass to it and localises the painter to the child's origin.
            for (const child_t& child : ordered) {
                send_paint(*child.item, painter, child.visible);
            }
            return;
        }

        // Top-down: the area an opaque child covers is hidden from the siblings BELOW it (Qt paints
        // bottom-up, so the covered ones are the earlier children). Subtracting it from the damage is
        // the occlusion rule: what an opaque child fills does not have to be painted under it.
        ::hwshqtb::gui::region_t covered;
        for (auto it = ordered.rbegin(); it != ordered.rend(); ++it) {
            it->visible = it->visible.subtracted(covered);
            if (it->item->opaque()) {
                covered.unite(it->rect.intersected(clip));
            }
        }
        // Bottom-up: the paint order is the z-order, and the visible sub-regions of one level are
        // disjoint, so dispatching them one clip at a time never blends a pixel twice. The ui layer
        // owns no pass policy: it asks the painter for one clip per visible rectangle and dispatches
        // there.
        for (const child_t& child : ordered) {
            for (const ::hwshqtb::gui::rect_t& area : child.visible.rects()) {
                send_paint(*child.item, painter, ::hwshqtb::gui::region_t{ area });
            }
        }
    }

    void widget_t::update() {
        update(rect());
    }

    void widget_t::update(::hwshqtb::gui::rect_t local) {
        unite_damage(local);   // exactly the rectangle the caller named, not the whole widget
        request_frame();       // and the frame, whether or not anything new was damaged
    }

    const ::hwshqtb::gui::region_t& widget_t::damage() const noexcept {
        return _damage;
    }

    void widget_t::translate_damage(::hwshqtb::gui::rect_t local, int dx, int dy) {
        if (local.isEmpty() || (dx == 0 && dy == 0) || _damage.is_empty()) {
            return;
        }
        const ::hwshqtb::gui::rect_t global =
            local.translated(map_to_global(::hwshqtb::gui::point_t{}));
        _damage = _damage.translated_within(global, dx, dy);
    }

    void widget_t::clear_damage() noexcept {
        _damage = ::hwshqtb::gui::region_t{};
    }

    void widget_t::repaint() {
        // The same damage record and the same request as update(); only the delivery differs. The
        // request is SENT, so the host handles it — publishes this damage and paints the frame — before
        // this returns (QWidget::repaint). No coalescing is involved: the frame is painted once, now.
        unite_damage(rect());
        if (::hwshqtb::metaobject::object_t* const receiver = request_receiver(); receiver != nullptr) {
            ::hwshqtb::metaobject::update_request_event_t request;
            (void)::hwshqtb::metaobject::core_application::send_event(receiver, &request);
            return;
        }
        // Without a host nobody can paint: fall back to the asynchronous request so a later frame that is
        // driven by hand still sees the damage.
        notify_repaint();
    }

    void widget_t::unite_damage(::hwshqtb::gui::rect_t local) {
        if (local.isEmpty()) {
            return;
        }
        // One rectangle, in window coordinates: the local origin mapped up the item chain, the local
        // extent unchanged. It is united into every WIDGET ancestor, so the root's damage is the union of
        // its whole subtree (Qt's QWidgetRepaintManager has exactly this shape). A non-widget ancestor has
        // no record to carry it.
        const ::hwshqtb::gui::rect_t global =
            local.translated(map_to_global(::hwshqtb::gui::point_t{}));
        for (item_t* item = this; item != nullptr;) {
            if (item->is_widget()) {
                static_cast<widget_t*>(item)->_damage.unite(global);
            }
            ::hwshqtb::metaobject::object_t* const parent = item->parent();
            item = (parent != nullptr && parent->is_item()) ? static_cast<item_t*>(parent) : nullptr;
        }
    }

    void widget_t::notify_repaint() {
        // 1. Record the damage. This is the widget layer's own concern: an item_t that is not a widget
        //    has no pixels, so it has nothing to record.
        unite_damage(rect());
        request_frame();
    }

    void widget_t::request_frame() {
        // The ONE channel the tree has to the outside world: the root's request RECEIVER (the host
        // object), which receives a coalescing repaint request (QEvent::UpdateRequest) at low
        // priority. The host prepares the frame (publishes the tree's damage and schedules its window)
        // when the event loop dispatches the request, so a whole burst of updates paints once.
        if (::hwshqtb::metaobject::object_t* const receiver = request_receiver(); receiver != nullptr) {
            ::hwshqtb::metaobject::core_application::post_event(
                receiver, new ::hwshqtb::metaobject::update_request_event_t,
                ::hwshqtb::metaobject::event_priority_enum::LOW);
        }
    }

    void widget_t::notify_scroll(::hwshqtb::gui::rect_t local, int dx, int dy) {
        if (dx == 0 && dy == 0) {
            return;
        }
        // Window coordinates: this widget's local origin mapped all the way up the same chain of
        // origin offsets the receiver's window expects.
        const ::hwshqtb::gui::point_t origin = map_to_global(::hwshqtb::gui::point_t{});
        const ::hwshqtb::gui::rect_t window_rect = local.translated(origin);
        if (::hwshqtb::metaobject::object_t* const receiver = request_receiver(); receiver != nullptr) {
            // Clipped to the host's area BEFORE it leaves the tree. A widget may be LARGER than the
            // window, so an unclipped rectangle is a coordinate a receiver mirroring pixels into a
            // buffer sized to the window cannot index — the library must never hand one over. An area
            // that is entirely out of view sends nothing at all.
            widget_t* top = this;
            while (widget_t* const parent = top->parent_widget()) {
                top = parent;
            }
            const ::hwshqtb::gui::rect_t visible = window_rect.intersected(top->rect());
            if (visible.isEmpty()) {
                return;
            }
            scroll_event_t request{ visible, dx, dy };
            (void)::hwshqtb::metaobject::core_application::send_event(receiver, &request);
            return;
        }
        // No host: the pixels cannot move, so the next frame has to repaint the whole area.
        update(local);
    }

    void widget_t::set_geometry_silently(::hwshqtb::gui::rect_t rect) {
        _placement.geometry = rect;
    }

    void widget_t::hovered_event(hovered_event_t* event) {
        // The default reaction is the state write: state, signal, repaint. A subclass that needs its
        // own hover feedback adds to this and calls it through (a row view damages the row bands).
        set_hovered(event->hovered());
    }

    void widget_t::focused_event(focused_event_t* event) {
        // The authority dispatched the event: mirror it into the visible copy. apply_focused() is the
        // ONE writer of the flag, and it emits focused_changed() and requests the repaint in order.
        apply_focused(event->has_focus());
    }

    META_OBJECT(widget_t);
}
