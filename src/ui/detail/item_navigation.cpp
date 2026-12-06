/// @file item_navigation.cpp
/// @brief The parent-step queries of the item tree (see item_navigation.h).

#include "item_navigation.h"

#include "hwshqtb/metaobject/object_t.h"
#include "hwshqtb/ui/item2d_t.h"
#include "hwshqtb/ui/item_t.h"

namespace hwshqtb::ui::detail {
    item_t* parent_item_of(::hwshqtb::metaobject::object_t& object) {
        ::hwshqtb::metaobject::object_t* const parent = object.parent();
        if (parent == nullptr || !parent->is_item()) {
            return nullptr;
        }
        return static_cast<item_t*>(parent);
    }

    const item_t* parent_item_of(const ::hwshqtb::metaobject::object_t& object) {
        ::hwshqtb::metaobject::object_t* const parent = object.parent();
        if (parent == nullptr || !parent->is_item()) {
            return nullptr;
        }
        return static_cast<const item_t*>(parent);
    }

    item2d_t* parent_item2d_of(item2d_t& item) {
        ::hwshqtb::metaobject::object_t* const parent = item.parent();
        if (parent == nullptr || !parent->is_item()) {
            return nullptr;
        }
        item_t* const parent_item = static_cast<item_t*>(parent);
        if (!parent_item->is_item2d()) {
            return nullptr;
        }
        return static_cast<item2d_t*>(parent_item);
    }

    const item2d_t* parent_item2d_of(const item2d_t& item) {
        ::hwshqtb::metaobject::object_t* const parent = item.parent();
        if (parent == nullptr || !parent->is_item()) {
            return nullptr;
        }
        const item_t* const parent_item = static_cast<const item_t*>(parent);
        if (!parent_item->is_item2d()) {
            return nullptr;
        }
        return static_cast<const item2d_t*>(parent_item);
    }
}
