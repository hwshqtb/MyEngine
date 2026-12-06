#ifndef HWSHQTB__UI__DETAIL__COORDINATE_MAPPING_H
#define HWSHQTB__UI__DETAIL__COORDINATE_MAPPING_H

/// @file coordinate_mapping.h
/// @brief The item-chain coordinate arithmetic the 2D layer and its hosts share (internal, not
///        installed).
///
/// @par The chain
/// An item's coordinates are relative to its parent item. The chain step is
/// detail::parent_item_of(); only a 2D ancestor contributes a rectangle origin, so an unplaced item
/// ancestor adds nothing and the walk continues past it.

#include "hwshqtb/gui/geometry.h"

namespace hwshqtb::ui {
    class item_t;
}

namespace hwshqtb::ui::detail {
    /// @brief The position of @p item's coordinate origin in the chain's outermost coordinates.
    /// @param item The item whose origin is asked.
    /// @return The sum of the top-left corners of @p item and its 2D item ancestors.
    ::hwshqtb::gui::point_t global_origin(const item_t& item);

    /// @brief Express @p local (a point in @p item's coordinates) in the chain's outermost coordinates.
    /// @param item The coordinate system @p local is expressed in.
    /// @param local The point in @p item's coordinates.
    /// @return @p local translated by global_origin().
    ::hwshqtb::gui::point_t to_outer(const item_t& item, ::hwshqtb::gui::point_t local);

    /// @brief Express @p outer (a point in the chain's outermost coordinates) in @p item's coordinates.
    /// @param item The coordinate system the result is expressed in.
    /// @param outer The point in the chain's outermost coordinates.
    /// @return @p outer translated by the negative of global_origin().
    ::hwshqtb::gui::point_t from_outer(const item_t& item, ::hwshqtb::gui::point_t outer);

    /// @brief The offset that maps a point of @p source's coordinates onto @p target's coordinates.
    /// @param target The coordinate system the result is expressed in.
    /// @param source The coordinate system the point is expressed in.
    /// @return global_origin(source) - global_origin(target).
    ::hwshqtb::gui::point_t offset_between(const item_t& target, const item_t& source);
}

#endif
