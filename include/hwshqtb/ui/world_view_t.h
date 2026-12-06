#ifndef HWSHQTB__UI__WORLD_VIEW_T_H
#define HWSHQTB__UI__WORLD_VIEW_T_H

/// @file world_view_t.h
/// @brief world_view_t: an item that presents another world inside its own rectangle.

#include "hwshqtb/gui/geometry.h"
#include "hwshqtb/gui/ray_t.h"
#include "hwshqtb/metaobject/object_pointer_t.h"
#include "hwshqtb/ui/export.h"
#include "hwshqtb/ui/item2d_t.h"
#include "hwshqtb/ui/world_t.h"

namespace hwshqtb::gui {
    class device_event_t;
    class input_event_t;
}

namespace hwshqtb::ui {

    /// @brief An item that presents another world inside its own rectangle (a nested world).
    ///
    /// @par What it is
    /// The view is a LEAF of the outer item tree: it answers hit() with itself for every point of its
    /// rectangle, and the presented world's items never take part in the outer tree's layout,
    /// painting, hit testing or focus. It is the one-item form of "a world inside a world".
    ///
    /// @par Ownership
    /// The presented world is NOT owned and is not reparented: the caller keeps it alive. The stored
    /// pointer is guarded, so destroying the world only clears it (the view then presents nothing).
    ///
    /// @par Coordinates
    /// The view's rectangle is its own coordinate system: in the view's coordinates the top-left is
    /// (0, 0), and the presented world's origin is that same point. A paint pass therefore reaches
    /// the view already translated to its origin and clipped to its rectangle (the parent item did
    /// both), and a pointer position inside rect() is already in the presented world's coordinates.
    /// The mapping follows the item's CURRENT rectangle: the parent clips and translates by the
    /// geometry the view holds at that pass, so a moved view presents its content at the new place.
    ///
    /// @par Two focus levels, two single foci
    /// Each world keeps its own single focus, and the two exist at the same time without affecting
    /// each other:
    ///  - the OUTER world's focus is the VIEW ITEM itself (set_focus() on the view is a normal focus
    ///    request, and the view holds it exactly while the outer world reports it as focus_item());
    ///  - the INNER world's focus is managed by the inner world alone: the view neither reads nor
    ///    sets it, and a press the view forwards may move it through the inner world's own policy.
    class HWSHQTB_UI_EXPORT world_view_t: public item2d_t {
        OBJECT

    public:
        /// @brief Construct a view that presents no world.
        /// @note presented_world() answers nullptr; painting and input forward nothing until
        ///       set_presented_world() installs a world.
        world_view_t();

        /// @brief Construct a view that presents @p presented.
        /// @param presented The world to present; it is NOT owned and must outlive the view. nullptr
        ///        presents nothing.
        explicit world_view_t(world_t* presented);

        world_view_t(const world_view_t&) = delete;
        world_view_t& operator=(const world_view_t&) = delete;
        world_view_t(world_view_t&&) = delete;
        world_view_t& operator=(world_view_t&&) = delete;

        /// @brief The presented world, or nullptr when nothing is presented or it was destroyed.
        /// @note noexcept.
        world_t* presented_world() const noexcept;

        /// @brief Present @p presented inside this view.
        /// @param presented The world to present; nullptr clears it. It is not owned: the caller keeps
        ///        it alive.
        /// @note The view requests no repaint by itself: it keeps no damage record, so the caller that
        ///       changed the content arranges the frame.
        void set_presented_world(world_t* presented);

        /// @brief The topmost item hit by @p ray: this view itself for a ray inside rect().
        /// @param ray The picking ray, in this item's coordinates.
        /// @return This view when rect().contains(ray.pixel_origin()); nullptr otherwise.
        /// @note The view is a LEAF: the presented world's items are never part of this answer, even
        ///       when the ray falls on one of them.
        item2d_t* hit(const ::hwshqtb::gui::ray_t& ray) const override;

    protected:
        /// @brief Paint the presented world inside this item's rectangle.
        /// @param event The pass; its painter is already translated to this item's origin and clipped
        ///        to its rectangle, and its damage is in this item's coordinates.
        /// @note The pass is forwarded to the presented world UNCHANGED: the view's own origin is the
        ///       presented world's origin, so there is no coordinate change to make. The parent's clip
        ///       is what keeps the presented content inside the rectangle.
        /// @note The pass stays a DEVICE-space pass: this call only forwards it, it never changes the
        ///       space itself.
        void paint_event(paint_event_t* event) override;

        /// @brief Forward one device-plane pointer step to the presented world.
        /// @param event The pointer step; its position is in this item's coordinates, which are also
        ///        the presented world's.
        /// @note A pointer position outside rect() is NOT forwarded: the view owns no point there, so
        ///       the step stays unconsumed and keeps bubbling in the outer tree.
        /// @note An inside position is dispatched to the presented world. The outer event is accepted
        ///       only when the presented world consumed it.
        void device_event(::hwshqtb::gui::device_event_t* event) override;

        /// @brief Forward a plane-less input step to the presented world while this view holds the
        ///        outer focus.
        /// @param event The key/text/wheel step.
        /// @note The step is forwarded only while the OUTER world's focus is this view: keys and text
        ///       belong to a focus, and the view is the outer level's focus station. The presented
        ///       world then routes the step to its own focus item, which is a different, independent
        ///       level.
        /// @note Without the outer focus nothing is forwarded and the event stays unconsumed.
        void input_event(::hwshqtb::gui::input_event_t* event) override;

    private:
        /// @brief The world this view presents; guarded, never owned.
        ::hwshqtb::metaobject::object_pointer_t<world_t> _presented;
    };
}

#endif
