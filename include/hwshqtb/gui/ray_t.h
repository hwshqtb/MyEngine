#ifndef HWSHQTB__GUI__RAY_T_H
#define HWSHQTB__GUI__RAY_T_H

/// @file ray_t.h
/// @brief The picking ray of the GUI layer: one ray in a parent coordinate system, and the pixel it
///        points at.
///
/// @par Header-only by design
/// A plain value type whose members must be usable in constant expressions, exactly like the types
/// in geometry.h: rounding the origin to a pixel is part of the hit-testing contract and is pinned by
/// a compile-time check.

#include "hwshqtb/gui/geometry.h"

namespace hwshqtb::gui {
    /// @brief One picking ray in a parent coordinate system.
    ///
    /// @par The 2D case
    /// A screen point IS an orthographic ray perpendicular to the paint plane: origin is the pixel,
    /// and the direction carries no information. hit() in the 2D layer therefore tests the rounded
    /// origin against the item rectangle, which is exactly what a point argument did before.
    ///
    /// @par The 3D case (later)
    /// A camera builds the same type from a screen point by inverse projection; the direction is then
    /// meaningful and hit() intersects it with the item's geometry.
    ///
    /// @par Coordinate system
    /// The ray is expressed in the coordinates of the item it is handed to, like every other point in
    /// this layer: a caller descending into a child translates it with translated().
    class ray_t {
        point_f_t _origin{};
        point_f_t _direction{};

    public:
        /// @brief Construct a ray at the origin with a zero direction (an orthographic ray through
        ///        the origin of the coordinate system).
        constexpr ray_t() noexcept = default;

        /// @brief Construct a ray from its origin and its direction.
        /// @param origin Where the ray starts, in the coordinate system it is expressed in.
        /// @param direction The direction of travel; the zero vector means an orthographic ray
        ///        perpendicular to the paint plane.
        constexpr ray_t(point_f_t origin, point_f_t direction) noexcept:
            _origin(origin),
            _direction(direction) { }

        /// @brief Where the ray starts.
        constexpr point_f_t origin() const noexcept {
            return _origin;
        }

        /// @brief The direction of travel.
        constexpr point_f_t direction() const noexcept {
            return _direction;
        }

        /// @brief A ray perpendicular to the paint plane through @p point (the 2D constructor).
        /// @param point The screen point the ray passes through.
        /// @return The orthographic ray through @p point; its direction is the zero vector.
        static constexpr ray_t from_point(point_t point) noexcept {
            return ray_t{ point_f_t{ static_cast<double>(point.x()), static_cast<double>(point.y()) }, point_f_t{} };
        }

        /// @brief The origin rounded to the containing pixel.
        /// @return The pixel the ray passes through.
        /// @note Rounds halves away from zero, the same rule as transform_t::map().
        /// @note Coordinates large enough to overflow int after rounding are not guarded against —
        ///       they are pixel positions.
        constexpr point_t pixel_origin() const noexcept {
            return point_t{ round_coordinate(_origin.x()), round_coordinate(_origin.y()) };
        }

        /// @brief This ray moved by @p delta (the parent -> child translation).
        /// @param delta The translation applied to the origin; the direction is a free vector and is
        ///        left unchanged.
        constexpr ray_t translated(point_t delta) const noexcept {
            return ray_t{
                point_f_t{ _origin.x() + static_cast<double>(delta.x()),
                           _origin.y() + static_cast<double>(delta.y()) },
                _direction,
            };
        }

        /// @brief Whether both the origins and both the directions are equal.
        friend constexpr bool operator==(ray_t a, ray_t b) noexcept {
            return a._origin == b._origin && a._direction == b._direction;
        }
    };
}

#endif
