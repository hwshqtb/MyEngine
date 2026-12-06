#ifndef HWSHQTB__UI__ITEM2D_T_H
#define HWSHQTB__UI__ITEM2D_T_H

/// @file item2d_t.h
/// @brief item2d_t: the 2D visual node — an item with a rectangle placement, size negotiation, the
///        parent-chain coordinate mapping and 2D hit testing.

#include <cstdint>
#include <limits>

#include "hwshqtb/gui/geometry.h"
#include "hwshqtb/gui/ray_t.h"
#include "hwshqtb/metaobject/flag_t.h"
#include "hwshqtb/ui/export.h"
#include "hwshqtb/ui/item_t.h"

namespace hwshqtb::ui {
    /// @brief The extent a maximum_size() starts at: no upper bound on either axis.
    /// @note INT_MAX on both axes. A maximum is never a negative sentinel, because every setter
    ///       clamps a negative component to 0, so "unbounded" needs its own named value.
    inline constexpr ::hwshqtb::gui::extent_t unbounded_extent{
        std::numeric_limits<int>::max(),
        std::numeric_limits<int>::max(),
    };

    /// @brief One bit of a layout alignment: where a layout puts an item inside a cell LARGER than it
    ///        (Qt's Qt::AlignmentFlag, horizontal and vertical halves).
    ///
    /// The horizontal bits (LEFT / RIGHT / HCENTER) and the vertical bits (TOP / BOTTOM / VCENTER) are
    /// two independent sets: a bit set on one axis places the item on that axis, and an axis without
    /// any bit keeps the item at the cell origin, filling the cell as far as its own hard constraints
    /// allow. Zero is therefore "fill the cell" (Qt's default alignment), which is what an item that
    /// never calls set_alignment() gets.
    ///
    /// @note The bits are not exclusive: a caller may set two horizontal bits at once. Qt does not
    ///       refuse that either — QLayoutItem::setAlignment() stores the word unchanged
    ///       (qtbase/src/widgets/kernel/qlayoutitem.cpp) and QWidgetItem::setGeometry() resolves it
    ///       at placement time, RIGHT before LEFT before HCENTER. The offset helpers below reproduce
    ///       exactly that precedence, so a contradictory pair is a documented, deterministic choice
    ///       rather than an error.
    enum struct alignment_flag : std::uint8_t {
        /// @brief No bit: fill the cell at its origin on both axes (the default).
        NONE = 0,
        /// @brief Place the item at the cell's left edge (Qt::AlignLeft).
        LEFT = 1u << 0,
        /// @brief Place the item at the cell's right edge (Qt::AlignRight).
        RIGHT = 1u << 1,
        /// @brief Centre the item horizontally in the cell (Qt::AlignHCenter).
        HCENTER = 1u << 2,
        /// @brief Place the item at the cell's top edge (Qt::AlignTop).
        TOP = 1u << 3,
        /// @brief Place the item at the cell's bottom edge (Qt::AlignBottom).
        BOTTOM = 1u << 4,
        /// @brief Centre the item vertically in the cell (Qt::AlignVCenter).
        VCENTER = 1u << 5,
    };

    /// @brief A bit set of alignment_flag values (the project's typed flag wrapper, QFlags shape).
    using alignment_t = ::hwshqtb::metaobject::flag_t<alignment_flag>;

    /// @brief The three horizontal bits (Qt's Qt::AlignHorizontal_Mask).
    inline constexpr alignment_t horizontal_alignment_mask =
        alignment_t{ alignment_flag::LEFT } | alignment_flag::RIGHT | alignment_flag::HCENTER;

    /// @brief The three vertical bits (Qt's Qt::AlignVertical_Mask).
    inline constexpr alignment_t vertical_alignment_mask =
        alignment_t{ alignment_flag::TOP } | alignment_flag::BOTTOM | alignment_flag::VCENTER;

    /// @brief The horizontal position of an item inside a cell WIDER than it (Qt's alignment rule).
    /// @param cell_extent The cell's width.
    /// @param item_extent The item's width.
    /// @param alignment The item's alignment; only the horizontal bits are read.
    /// @return 0 when the cell leaves no room (item_extent >= cell_extent) or when no horizontal bit
    ///         is set, cell_extent - item_extent for RIGHT, and half of that for HCENTER (integer
    ///         division, so an odd spare pixel stays on the right).
    /// @note The precedence is Qt's, from QWidgetItem::setGeometry()
    ///       (qtbase/src/widgets/kernel/qlayoutitem.cpp): AlignRight is tested first, AlignLeft
    ///       second, and the centring is the fallback. LEFT|RIGHT and RIGHT|HCENTER therefore go
    ///       right, LEFT|HCENTER stays left, and all three go right. Qt does not refuse the
    ///       combination, and neither does this library.
    /// @note An axis with NO bit is not centred here: it keeps the cell origin (the "fill the cell"
    ///       default). Qt's own placement falls back to centring on such an axis; this library cannot
    ///       follow that without moving every unaligned item, so NONE is fill on both axes.
    /// @note Header-only so the layouts and a caller measuring the same cell share one rule.
    inline int horizontal_alignment_offset(int cell_extent, int item_extent,
                                           alignment_t alignment) noexcept {
        if (item_extent >= cell_extent) {
            return 0; // no room inside the cell (fill, or an overfull item): the origin wins
        }
        const alignment_t bits = alignment & horizontal_alignment_mask;
        if (!static_cast<bool>(bits)) {
            return 0; // no horizontal bit: fill the cell
        }
        if (static_cast<bool>(bits & alignment_flag::RIGHT)) {
            return cell_extent - item_extent;
        }
        if (static_cast<bool>(bits & alignment_flag::LEFT)) {
            return 0;
        }
        return (cell_extent - item_extent) / 2;
    }

    /// @brief The vertical position of an item inside a cell TALLER than it (Qt's alignment rule).
    /// @param cell_extent The cell's height.
    /// @param item_extent The item's height.
    /// @param alignment The item's alignment; only the vertical bits are read.
    /// @return 0 when the cell leaves no room (item_extent >= cell_extent) or when no vertical bit is
    ///         set, cell_extent - item_extent for BOTTOM, and half of that for VCENTER (integer
    ///         division, so an odd spare pixel stays at the bottom).
    /// @note The same Qt source and the same per-axis rule as horizontal_alignment_offset():
    ///       AlignBottom is tested first, AlignTop second, VCENTER is the fallback, and an axis
    ///       without a bit keeps the cell origin.
    /// @note Header-only for the same reason as its horizontal counterpart.
    inline int vertical_alignment_offset(int cell_extent, int item_extent,
                                         alignment_t alignment) noexcept {
        if (item_extent >= cell_extent) {
            return 0; // no room inside the cell (fill, or an overfull item): the origin wins
        }
        const alignment_t bits = alignment & vertical_alignment_mask;
        if (!static_cast<bool>(bits)) {
            return 0; // no vertical bit: fill the cell
        }
        if (static_cast<bool>(bits & alignment_flag::BOTTOM)) {
            return cell_extent - item_extent;
        }
        if (static_cast<bool>(bits & alignment_flag::TOP)) {
            return 0;
        }
        return (cell_extent - item_extent) / 2;
    }

    /// @brief How a layout may size an item along one axis (the QSizePolicy::Policy subset W2 needs).
    enum struct size_policy_enum {
        /// @brief Keep size_hint() and do not absorb spare space (Qt: Fixed).
        /// @note A layout does not shrink it below size_hint(): the floor is max(size_hint(),
        ///       minimum_size_hint()), not minimum_size_hint(). Only the overfull rule, which cuts the
        ///       biggest item first, can take it below that floor.
        FIXED,
        /// @brief Keep size_hint(), may shrink to minimum_size_hint(), never grows (Qt: Preferred).
        PREFERRED,
        /// @brief Absorb the layout's spare space, in proportion to stretch() (Qt: Expanding).
        EXPANDING,
    };

    /// @brief Where a 2D item sits: an axis-aligned rectangle in the PARENT item's coordinates.
    ///
    /// @par Coordinates
    /// geometry is relative to the parent item, exactly like every other 2D rectangle of the
    /// layer: the parent's layout writes it through set_geometry(), and rect() is the same
    /// rectangle in this item's own coordinates.
    class HWSHQTB_UI_EXPORT item2d_placement_t: public item_placement_t {
    public:
        item2d_placement_t() = default;
        /// @brief The rectangle in the PARENT item's coordinates.
        ::hwshqtb::gui::rect_t geometry{};
    };

    /// @brief The 2D visual node: an item with a rectangle placement, size negotiation and 2D hit
    ///        testing (the QWidget/QGraphicsItem role, without the container behaviour).
    ///
    /// @par What this layer is
    /// Every visual element that lives in the window's pixel space derives from this class:
    /// widgets, the immediate host and (later) any custom 2D element. A visual element that is not 2D
    /// derives from item_t directly instead (ui::item3d_t); a world is not an item at all (it is an
    /// object_t container).
    ///
    /// @par Geometry
    /// geometry() is relative to the parent item. rect() is the same rectangle in this item's own
    /// coordinates ({0, 0} plus the geometry size), and hit()/paint_event() work in those coordinates.
    ///
    /// @par Size model: opinions versus constraints
    /// An item states its size twice over, and the two must never be mixed:
    ///  - size_hint() / minimum_size_hint() are OPINIONS about the content. An implementation reads
    ///    its own content only and must NOT read minimum_size() / maximum_size();
    ///  - minimum_size() / maximum_size() are the HARD constraints a caller installs.
    /// A layout asks only the effective triple — effective_size_hint(), effective_minimum_size(),
    /// effective_maximum_size() — and a container aggregating its children asks that same triple of
    /// every child. set_fixed_size() adds no third source of truth: it is minimum_size() ==
    /// maximum_size().
    ///
    /// @par Alignment
    /// alignment() says where a layout puts this item inside its cell when the cell came out larger
    /// than the item; alignment_flag::NONE (the default) fills the cell at its origin. Each axis is
    /// independent and an axis without a bit keeps the origin, so an item that never sets an
    /// alignment, and every item on an unaligned axis, keeps exactly the geometry it had before the
    /// alignment existed. The horizontal_alignment_offset() / vertical_alignment_offset() helpers are
    /// the shared rule the layouts apply.
    ///
    /// @par The covariant accessors
    /// placement() narrows item_t::placement() to item2d_placement_t, so a caller holding an
    /// item2d_t reads the rectangle without a cast.
    class HWSHQTB_UI_EXPORT item2d_t: public item_t {
        OBJECT

    public:
        ~item2d_t() override = default;

        /// @brief Whether this object is a 2D item; always true here.
        /// @note The marker the 2D traversals ask for (see item_t::is_item2d()).
        /// @note Hidden from the meta-info, like the base declaration.
        [[= ::hwshqtb::metaobject::make_hidden()]]
        bool is_item2d() const noexcept override {
            return true;
        }

        /// @brief The rectangle placement of this item.
        /// @return The geometry stored on this item (see item2d_placement_t).
        /// @note This is the COVARIANT narrowing of item_t::placement().
        /// @note noexcept.
        const item2d_placement_t& placement() const noexcept override;

        /// @brief The rectangle relative to the parent item (the `geometry` property).
        /// @note NON-virtual: the rectangle is item STATE. set_geometry() is the one writer, and a
        ///       subclass that could answer something else would make a layout's placement and the
        ///       painted pixels disagree.
        /// @note This is a STRUCT-typed property: rect_t is a canonical type, so the reflection
        ///       surface carries it like any other value.
        /// @note noexcept.
        [[= ::hwshqtb::metaobject::make_property("geometry", "set_geometry", "geometry_changed")]]
        ::hwshqtb::gui::rect_t geometry() const noexcept;

        /// @brief Move/resize the item relative to its parent.
        /// @param rect The new rectangle, in the parent's coordinates.
        /// @note NON-virtual: the value is stored, then the state's signal is emitted, then a
        ///       geometry_event_t is dispatched (which runs geometry_event()), then the
        ///       item asks for its own repaint. Installing the rectangle the item already holds is a
        ///       no-op: no signal, no event, no damage.
        /// @note The SIGNAL is the property notification (any origin); the EVENT is the item's own
        ///       reaction hook, and a subclass overrides that one, never this setter.
        void set_geometry(::hwshqtb::gui::rect_t rect);

        /// @brief Emitted when set_geometry() really changed the rectangle.
        /// @param geometry The new rectangle, in the parent item's coordinates.
        SIGNAL(void geometry_changed(::hwshqtb::gui::rect_t geometry) const)

        /// @brief Emitted when set_minimum_size() really changed the lower bound.
        /// @param minimum_size The new lower bound.
        SIGNAL(void minimum_size_changed(::hwshqtb::gui::extent_t minimum_size) const)

        /// @brief Emitted when set_maximum_size() really changed the upper bound.
        /// @param maximum_size The new upper bound.
        SIGNAL(void maximum_size_changed(::hwshqtb::gui::extent_t maximum_size) const)

        /// @brief Emitted when set_horizontal_policy() really changed the horizontal policy.
        /// @param policy The new horizontal policy.
        SIGNAL(void horizontal_policy_changed(size_policy_enum policy) const)

        /// @brief Emitted when set_vertical_policy() really changed the vertical policy.
        /// @param policy The new vertical policy.
        SIGNAL(void vertical_policy_changed(size_policy_enum policy) const)

        /// @brief Emitted when set_stretch() really changed the growth weight.
        /// @param stretch The new (negative-clamped) weight.
        SIGNAL(void stretch_changed(int stretch) const)

        /// @brief Emitted when set_opaque() really changed the opacity declaration.
        /// @param opaque The new declaration.
        SIGNAL(void opaque_changed(bool opaque) const)

        /// @brief The item rectangle in its own coordinates: {{0, 0}, geometry()'s size}.
        ::hwshqtb::gui::rect_t rect() const noexcept;

        /// @brief The natural size this item asks for (Qt's sizeHint): the item's OPINION.
        /// @return {0, 0} by default: an item that claims no space of its own.
        /// @note An opinion about the content: an implementation must not read the hard constraints
        ///       (minimum_size() / maximum_size()). The layouts clamp this hint themselves.
        /// @note This is an EXTENSION POINT: an item with content to show overrides it with the size
        ///       that content needs; "no opinion" is the honest default for a contentless item.
        virtual ::hwshqtb::gui::extent_t size_hint() const;

        /// @brief The smallest size a layout may shrink this item to (Qt's minimumSizeHint).
        /// @return {0, 0} by default, for the same reason as size_hint().
        /// @note An opinion as well: it says what the content needs at minimum, not what a caller
        ///       demanded. The hard floor is minimum_size(), reached through
        ///       effective_minimum_size().
        /// @note This is an EXTENSION POINT: a container that aggregates children answers the floor
        ///       they impose.
        virtual ::hwshqtb::gui::extent_t minimum_size_hint() const;

        /// @brief The lower bound of the hard size constraints (Qt's minimumSize).
        /// @return {0, 0} until a setter raises it.
        /// @note A CONSTRAINT, not an opinion: the size_hint() / minimum_size_hint() virtuals never
        ///       read it. Only the effective_*() triple below applies it.
        /// @note The `minimum_size` property: written by set_minimum_size() (the single-axis setters
        ///       are its convenience forms), announced by minimum_size_changed().
        /// @note noexcept.
        [[= ::hwshqtb::metaobject::make_property("minimum_size", "set_minimum_size", "minimum_size_changed")]]
        ::hwshqtb::gui::extent_t minimum_size() const noexcept;

        /// @brief The upper bound of the hard size constraints (Qt's maximumSize).
        /// @return unbounded_extent (INT_MAX on both axes) until a setter lowers it.
        /// @note The `maximum_size` property: written by set_maximum_size() (the single-axis setters
        ///       are its convenience forms), announced by maximum_size_changed().
        /// @note noexcept.
        [[= ::hwshqtb::metaobject::make_property("maximum_size", "set_maximum_size", "maximum_size_changed")]]
        ::hwshqtb::gui::extent_t maximum_size() const noexcept;

        /// @brief Install the lower bound of BOTH axes (Qt's setMinimumSize).
        /// @param size The new minimum; a negative component is treated as 0.
        /// @note minimum_size() <= maximum_size() is an invariant: a minimum above the current
        ///       maximum RAISES the maximum to it (the value being installed wins, the bound that
        ///       would contradict it follows).
        /// @note It changes constraint state only: it does not resize the item by itself. A real
        ///       change emits minimum_size_changed(), asks the parent layout to re-apply through
        ///       update_geometry() and requests a repaint, in that order.
        void set_minimum_size(::hwshqtb::gui::extent_t size);

        /// @brief Install the upper bound of BOTH axes (Qt's setMaximumSize).
        /// @param size The new maximum; a negative component is treated as 0.
        /// @note The invariant holds here too: a maximum below the current minimum LOWERS the
        ///       minimum to it.
        /// @note It changes constraint state only: it does not resize the item by itself. A real
        ///       change emits maximum_size_changed(), asks the parent layout to re-apply through
        ///       update_geometry() and requests a repaint, in that order.
        void set_maximum_size(::hwshqtb::gui::extent_t size);

        /// @brief Ask the parent's layout to re-apply this item's place after its size requirements
        ///        changed (Qt's QWidget::updateGeometry()).
        /// @note A plain call, not an event: the parent's layout owns this item's place, so the
        ///       notification has exactly one destination and carries no payload.
        void update_geometry();

        /// @brief Install a FIXED size constraint on BOTH axes.
        /// @param size The constrained size; a negative component is treated as 0.
        /// @note Exactly set_minimum_size(size) followed by set_maximum_size(size): a fixed size is
        ///       NOT separate state, it is minimum_size() == maximum_size() == size.
        /// @note It does not resize the item by itself: re-apply the parent layout (relayout() on the
        ///       parent, or the next resize) for the constraint to take effect.
        void set_fixed_size(::hwshqtb::gui::extent_t size);

        /// @brief Whether BOTH axes are pinned by the constraints.
        /// @return true only when minimum_size() == maximum_size() and that size is not empty
        ///         (positive on both axes); pinning one axis alone is not a fixed size, and an empty
        ///         size means "no constraint" — so has_fixed_size() answers false for
        ///         set_fixed_size({0, 0}).
        /// @note noexcept.
        bool has_fixed_size() const noexcept;

        /// @brief The pinned size: minimum_size() when has_fixed_size(), {0, 0} otherwise.
        /// @note noexcept.
        ::hwshqtb::gui::extent_t fixed_size() const noexcept;

        /// @brief Set only the width of the lower bound (Qt's setMinimumWidth).
        /// @param width The new minimum width; a negative value is treated as 0, and the height of
        ///        minimum_size() stays as it is.
        /// @note Equivalent to set_minimum_size({width, minimum_size().height()}).
        void set_minimum_width(int width);

        /// @brief Set only the height of the lower bound (Qt's setMinimumHeight).
        /// @param height The new minimum height; a negative value is treated as 0.
        /// @note Equivalent to set_minimum_size({minimum_size().width(), height}).
        void set_minimum_height(int height);

        /// @brief Set only the width of the upper bound (Qt's setMaximumWidth).
        /// @param width The new maximum width; a negative value is treated as 0.
        /// @note Equivalent to set_maximum_size({width, maximum_size().height()}).
        void set_maximum_width(int width);

        /// @brief Set only the height of the upper bound (Qt's setMaximumHeight).
        /// @param height The new maximum height; a negative value is treated as 0.
        /// @note Equivalent to set_maximum_size({maximum_size().width(), height}).
        void set_maximum_height(int height);

        /// @brief Pin only the width: minimum width == maximum width == @p width (Qt's
        ///        setFixedWidth).
        /// @param width The pinned width; a negative value is treated as 0.
        /// @note Equivalent to set_minimum_width(width) followed by set_maximum_width(width); the
        ///       height keeps whatever bounds it had, so has_fixed_size() stays false unless the
        ///       height was pinned too.
        void set_fixed_width(int width);

        /// @brief Pin only the height: minimum height == maximum height == @p height (Qt's
        ///        setFixedHeight).
        /// @param height The pinned height; a negative value is treated as 0.
        /// @note Equivalent to set_minimum_height(height) followed by set_maximum_height(height); the
        ///       width keeps whatever bounds it had.
        void set_fixed_height(int height);

        /// @brief The size a layout should give this item (QWidgetItem::sizeHint):
        ///        clamp(max(size_hint(), minimum_size_hint()), minimum_size(), maximum_size()).
        /// @note NON-virtual on purpose: this is the one size question a layout asks of any item, and
        ///       no subclass may change how the constraints are applied.
        ::hwshqtb::gui::extent_t effective_size_hint() const;

        /// @brief The smallest size a layout may shrink this item to (Qt's qSmartMinSize), per axis.
        /// @note The floor depends on the size policy of that axis: PREFERRED and EXPANDING shrink to
        ///       minimum_size_hint(); FIXED does not shrink at all and keeps max(size_hint(),
        ///       minimum_size_hint()). The result is clamped into [minimum_size(), maximum_size()].
        /// @note This is the compression floor, not a guarantee: when even the floors do not fit the
        ///       available space, the overfull rule cuts the biggest items first — a FIXED item
        ///       included — so a layout may still place an item below this size.
        ::hwshqtb::gui::extent_t effective_minimum_size() const;

        /// @brief The largest size a layout may give this item: maximum_size().
        ::hwshqtb::gui::extent_t effective_maximum_size() const;

        /// @brief The horizontal size policy (preferred by default).
        /// @note The `horizontal_policy` property: written by set_horizontal_policy(), announced by
        ///       horizontal_policy_changed().
        [[= ::hwshqtb::metaobject::make_property("horizontal_policy", "set_horizontal_policy", "horizontal_policy_changed")]]
        size_policy_enum horizontal_policy() const;

        /// @brief The vertical size policy (preferred by default).
        /// @note The `vertical_policy` property: written by set_vertical_policy(), announced by
        ///       vertical_policy_changed().
        [[= ::hwshqtb::metaobject::make_property("vertical_policy", "set_vertical_policy", "vertical_policy_changed")]]
        size_policy_enum vertical_policy() const;

        /// @brief Install the horizontal size policy: the write end of the `horizontal_policy`
        ///        property.
        /// @param policy The new horizontal policy; the vertical one is left untouched.
        /// @note A real change emits horizontal_policy_changed(). It changes no geometry by itself:
        ///       the parent layout has to be re-applied for the new policy to take effect.
        void set_horizontal_policy(size_policy_enum policy);

        /// @brief Install the vertical size policy: the write end of the `vertical_policy` property.
        /// @param policy The new vertical policy; the horizontal one is left untouched.
        /// @note A real change emits vertical_policy_changed(). It changes no geometry by itself
        ///       either.
        void set_vertical_policy(size_policy_enum policy);

        /// @brief Set both size policies (a convenience form that writes TWO properties at once).
        /// @param horizontal The horizontal policy.
        /// @param vertical The vertical policy (defaults to preferred).
        /// @note Exactly set_horizontal_policy(horizontal) followed by
        ///       set_vertical_policy(vertical): each axis goes through its own write end, so it
        ///       announces its own notifier on a real change and an unchanged axis stays silent.
        void set_size_policy(size_policy_enum horizontal,
                             size_policy_enum vertical = size_policy_enum::PREFERRED);

        /// @brief The weight used when a layout distributes spare space to expanding items.
        /// @return The stretch, 0 by default (an expanding item among zero-stretch siblings shares
        ///         equally).
        /// @note The `stretch` property: written by set_stretch(), announced by stretch_changed().
        [[= ::hwshqtb::metaobject::make_property("stretch", "set_stretch", "stretch_changed")]]
        int stretch() const;

        /// @brief Set the growth weight (Qt's QBoxLayout stretch factor).
        /// @param stretch The weight; a negative value is treated as 0.
        /// @note A real change emits stretch_changed(). The setter changes no geometry by itself: the
        ///       parent layout has to be re-applied for the new weight to take effect.
        void set_stretch(int stretch);

        /// @brief The alignment inside the layout cell (alignment_flag::NONE by default).
        /// @note noexcept.
        alignment_t alignment() const noexcept;

        /// @brief How a layout places this item inside a cell LARGER than the item (Qt's alignment
        ///        flags).
        /// @param alignment The new alignment; alignment_flag::NONE (zero) means "fill the cell", which
        ///        is the current behaviour and the default, so an item that never sets alignment keeps
        ///        its geometry.
        /// @note Each axis is independent: the horizontal bits move the item horizontally and the
        ///       vertical bits vertically, while an axis without any bit stays at the cell origin. A
        ///       contradictory pair is stored as it is and resolved at placement time (RIGHT beats LEFT
        ///       beats HCENTER, BOTTOM beats TOP beats VCENTER), exactly like Qt's
        ///       QWidgetItem::setGeometry(); nothing is refused.
        /// @note Alignment only ever MOVES the item: it never resizes it. When the cell is not larger
        ///       than the item (a fill, or an overfull axis) the bits have no room and change nothing.
        /// @note A box layout also reads the bits of its MAIN axis as a size cap: on an aligned axis
        ///       the item never grows past effective_size_hint() and takes no share of the spare
        ///       space, so an EXPANDING item that carries a bit on that axis keeps its hint size.
        /// @note It changes no geometry by itself, and it requests no re-layout: re-apply the parent
        ///       layout (relayout()) for the new placement to take effect, as after set_fixed_size().
        void set_alignment(alignment_t alignment);

        /// @brief Whether this item fills its whole rectangle with opaque pixels (Qt's
        ///        WA_OpaquePaintEvent).
        /// @return true only when paint_event() covers every pixel of rect() with an alpha of 255.
        /// @note The `opaque` property: written by set_opaque(), announced by opaque_changed().
        /// @note noexcept.
        [[= ::hwshqtb::metaobject::make_property("opaque", "set_opaque", "opaque_changed")]]
        bool opaque() const noexcept;

        /// @brief Declare whether this item fills its whole rectangle with opaque pixels.
        /// @param opaque The new declaration; false by default.
        /// @note The declaration is a PROMISE to the paint traversal: a fully opaque item hides the
        ///       siblings under it inside its rectangle, so they are not painted there (that is the
        ///       occlusion culling). Declaring an item opaque that leaves parts of its rectangle
        ///       undrawn makes those pixels show the cleared background instead of the sibling.
        /// @note An item that draws only part of its rectangle (a text run, an indicator, a groove)
        ///       must stay non-opaque even when every pixel it does draw is solid.
        /// @note Set it before the item is painted — a control does it in its constructor. A real
        ///       change emits opaque_changed(), but the setter records no damage by itself, so a LATER
        ///       change needs an explicit update() to repaint what the item covers.
        void set_opaque(bool opaque);

        /// @brief The rectangle of this item's coordinates in which @p child is visible and
        ///        hit-testable (the container-level clip of that child's subtree).
        ///
        /// This is the ONE rule shared by the paint side and the input side: paint_item_children()
        /// clips a child to it and hit() refuses a point outside it, so the pixels a child may draw
        /// and the points it may receive cannot diverge.
        ///
        /// @param child An item child of this item.
        /// @return rect() by default: a child is shown and hit everywhere inside the item, and the
        ///         partly-outside case is handled by the painter's clip and the rect() test in hit().
        /// @note A container that shows one OVERSIZED child through a window into it overrides this
        ///       and answers that window (scroll_view_t does for its content); the child then owns
        ///       only the points inside the window, and what it draws outside is clipped away.
        /// @note Per child, not per container: a container may clip one child while its siblings —
        ///       the scroll bars of a scroll area, which lie BESIDE the viewport — stay unclipped.
        virtual ::hwshqtb::gui::rect_t items_rect(const item2d_t& child) const;

        /// @brief Map a point from this item's coordinates to the top-level (global) coordinates.
        /// @param point The point in this item's local coordinates.
        /// @return The point in the coordinate system of the topmost item of the chain (the sum of
        ///         every geometry origin up to, and including, the topmost item).
        /// @note The walk stops at the first ancestor that is not an item: a non-item object has no
        ///       coordinate system to contribute.
        ::hwshqtb::gui::point_t map_to_global(::hwshqtb::gui::point_t point) const override;

        /// @brief The inverse of map_to_global().
        /// @param point The point in global coordinates.
        /// @return The point in this item's local coordinates.
        ::hwshqtb::gui::point_t map_from_global(::hwshqtb::gui::point_t point) const override;

        /// @brief The deepest 2D item hit by @p ray, or nullptr when nothing was hit.
        /// @param ray The picking ray, in THIS item's coordinates.
        /// @return The hit item, or nullptr when the ray misses this item and every descendant.
        /// @note The default answers nullptr, exactly like item_t::hit(): hit testing is the
        ///       container's traversal, and a leaf that owns no points is not hit-testable.
        item2d_t* hit(const ::hwshqtb::gui::ray_t& ray) const override;

        /// @brief Event entry point: dispatch the 2D state events (geometry change, size constraint
        ///        change, content change) to their handlers (QObject::event's counterpart).
        /// @param event The event; nullptr answers false.
        /// @return true when one of the 2D events was dispatched; otherwise item_t::event()'s answer.
        /// @note A 2D state event is handled HERE, inside this call: the matching virtual handler runs
        ///       synchronously, so the state and the reaction cannot be observed apart.
        /// @note Every other type falls through to item_t::event() unchanged, which is what keeps the
        ///       item-level state events and the core layer's meta-call / timer / child behaviour
        ///       working.
        bool event(::hwshqtb::metaobject::event_t* event) override;

    protected:
        /// @brief Construct an unplaced 2D item.
        /// @note Protected like item_t's: a directly constructed item2d_t would be a silent no-op
        ///       in the tree.
        item2d_t() = default;

        /// @brief React to the item rectangle having changed.
        /// @param event The event; the new rectangle is already stored on the item.
        /// @note This is an EXTENSION POINT: a container re-lays its children out here (widget_t
        ///       does), so the handler runs BEFORE the repaint request set_geometry() makes — the
        ///       children have already asked for their own damage when the frame is scheduled.
        /// @note Hidden from the meta-info for the same reason as paint_event().
        [[= ::hwshqtb::metaobject::make_hidden()]]
        virtual void geometry_event(geometry_event_t* event);

        /// @brief The rectangle placement; written by set_geometry().
        item2d_placement_t _placement;
        /// @brief The horizontal growth/shrink policy.
        size_policy_enum _horizontal_policy = size_policy_enum::PREFERRED;
        /// @brief The vertical growth/shrink policy.
        size_policy_enum _vertical_policy = size_policy_enum::PREFERRED;
        /// @brief The growth weight used when spare space is distributed.
        int _stretch = 0;
        /// @brief Where a layout puts this item inside a cell larger than it (NONE = fill the cell).
        alignment_t _alignment{};
        /// @brief The lower bound of the hard size constraints.
        ::hwshqtb::gui::extent_t _minimum_size{};
        /// @brief The upper bound of the hard size constraints.
        ::hwshqtb::gui::extent_t _maximum_size = unbounded_extent;

    private:
        /// @brief Whether this item fills its whole rectangle opaquely (see set_opaque()).
        bool _opaque = false;
    };

    /// @brief Paint @p root and its item2d_t subtree into @p painter over @p damage.
    /// @param root The subtree root; its geometry is in the painter's current (parent) coordinates.
    /// @param painter The painter of this pass; its clip is the area to paint.
    /// @param damage The area to paint, in the painter's current (parent) coordinates; empty here or
    ///        outside @p root's rectangle paints nothing.
    /// @note This is the composition entry for a caller that owns no window. Painting is event
    ///       dispatch: this function prepares the root's painter and sends ONE paint_event_t; the
    ///       root paints itself and relays the event to its item2d_t children.
    /// @note A hidden @p root paints nothing (neither itself nor its subtree), so its damage survives
    ///       the pass for the frame that reaches it.
    /// @note The painter is left exactly as it arrived: the save/translate/clip this function adds
    ///       is balanced before it returns, so an empty pass too leaves no state behind.
    void HWSHQTB_UI_EXPORT paint_tree(item2d_t& root, ::hwshqtb::gui::painter_t& painter,
                                      const ::hwshqtb::gui::region_t& damage);

    /// @brief Whether a mouse press inside @p item moves the focus to it.
    /// @param item The candidate (a widget or an immediate host).
    /// @return true when @p item can hold focus (visible in the window, enabled, not no_focus) and its
    ///         policy is click_focus or strong_focus.
    /// @note Header-only: the world's press rule and the immediate host's inner rule share this one
    ///       predicate, so both hosts agree on what "clickable focus" means.
    inline bool accepts_click_focus(const item2d_t& item) {
        const focus_policy_enum policy = item.focus_policy();
        return item.is_focusable()
            && (policy == focus_policy_enum::CLICK_FOCUS || policy == focus_policy_enum::STRONG_FOCUS);
    }
}

#endif
