#ifndef HWSHQTB__METAOBJECT__STRING_VIEW_KEY_HPP
#define HWSHQTB__METAOBJECT__STRING_VIEW_KEY_HPP

/// @file string_view_key.hpp
/// @brief The transparent string_view functors the keyed containers share: a hash, an equality
///        comparison and a strict weak ordering.
///
/// @par Why transparent
/// A container keyed by std::string can be looked up with a std::string_view when its hash and
/// equality (or comparator) declare `is_transparent`: the operation sees the view and the key without
/// building a temporary std::string, so a lookup allocates nothing.
///
/// @par Why one header
/// The three functors are the whole spelling rule of a heterogeneous lookup; every container that
/// wants it reuses these instead of writing its own copy, so the rule exists once.

#include <cstddef>
#include <functional>
#include <string_view>

namespace hwshqtb::metaobject {
    /// @brief Transparent hash of a string_view: hashes any spelling of the key, allocating nothing.
    /// @note A hash HIT is not equality; a container compares the stored key with string_view_equal_t.
    struct string_view_hash_t {
        /// @brief Mark the functor transparent so heterogeneous lookups compile.
        using is_transparent = void;

        /// @brief Hash one spelling of a key.
        /// @param text The key spelling.
        /// @return The hash of @p text.
        /// @note noexcept.
        std::size_t operator()(std::string_view text) const noexcept {
            return std::hash<std::string_view>{}(text);
        }
    };

    /// @brief Transparent equality of two string_view spellings of a key.
    struct string_view_equal_t {
        /// @brief Mark the functor transparent so heterogeneous lookups compile.
        using is_transparent = void;

        /// @brief Compare two spellings of a key.
        /// @param left One spelling.
        /// @param right The other spelling.
        /// @return true when both spell the same key.
        /// @note noexcept.
        bool operator()(std::string_view left, std::string_view right) const noexcept {
            return left == right;
        }
    };

    /// @brief Transparent strict weak ordering of two string_view spellings of a key.
    struct string_view_less_t {
        /// @brief Mark the functor transparent so heterogeneous lookups compile.
        using is_transparent = void;

        /// @brief Order two spellings of a key.
        /// @param left One spelling.
        /// @param right The other spelling.
        /// @return true when @p left sorts before @p right.
        /// @note noexcept.
        bool operator()(std::string_view left, std::string_view right) const noexcept {
            return left < right;
        }
    };
}

#endif
