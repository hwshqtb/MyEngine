#ifndef HWSHQTB__UI__DETAIL__ITEM_NAVIGATION_H
#define HWSHQTB__UI__DETAIL__ITEM_NAVIGATION_H

/// @file item_navigation.h
/// @brief The parent-step queries of the item tree (internal, not installed).

namespace hwshqtb {
    namespace metaobject {
        class object_t;
    }
}

namespace hwshqtb::ui {
    class item_t;
    class item2d_t;
}

namespace hwshqtb::ui::detail {
    /// @brief The parent item of @p object, or nullptr when the object parent is not an item.
    /// @param object The object whose parent chain is asked.
    /// @return The parent as an item; nullptr for a root or a non-item parent.
    item_t* parent_item_of(::hwshqtb::metaobject::object_t& object);
    /// @brief The parent item of @p object, or nullptr when the object parent is not an item.
    /// @param object The object whose parent chain is asked.
    /// @return The parent as an item; nullptr for a root or a non-item parent.
    const item_t* parent_item_of(const ::hwshqtb::metaobject::object_t& object);

    /// @brief The parent 2D item of @p item, or nullptr when the object parent is not a 2D item.
    /// @param item The 2D item whose parent chain is asked.
    /// @return The parent as a 2D item; nullptr for a root, a non-item parent or an unplaced item.
    /// @note The coordinate walks stop at the first ancestor that is not a 2D item: an unplaced item
    ///       contributes no rectangle origin, so it has no coordinate to add.
    item2d_t* parent_item2d_of(item2d_t& item);
    /// @brief The parent 2D item of @p item, or nullptr when the object parent is not a 2D item.
    /// @param item The 2D item whose parent chain is asked.
    /// @return The parent as a 2D item; nullptr for a root, a non-item parent or an unplaced item.
    /// @note The coordinate walks stop at the first ancestor that is not a 2D item: an unplaced item
    ///       contributes no rectangle origin, so it has no coordinate to add.
    const item2d_t* parent_item2d_of(const item2d_t& item);
}

#endif
