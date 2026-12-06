/// @file coordinate_mapping.cpp
/// @brief The item-chain coordinate arithmetic the 2D layer and its hosts share (see
///        coordinate_mapping.h).

#include "coordinate_mapping.h"

#include "item_navigation.h"
#include "hwshqtb/ui/item2d_t.h"
#include "hwshqtb/ui/item_t.h"

namespace hwshqtb::ui::detail {
    ::hwshqtb::gui::point_t global_origin(const item_t& item) {
        ::hwshqtb::gui::point_t origin{};
        for (const item_t* current = &item; current != nullptr;
             current = parent_item_of(*current)) {
            if (current->is_item2d()) {
                origin += static_cast<const item2d_t*>(current)->geometry().top_left();
            }
        }
        return origin;
    }

    ::hwshqtb::gui::point_t to_outer(const item_t& item, ::hwshqtb::gui::point_t local) {
        return local + global_origin(item);
    }

    ::hwshqtb::gui::point_t from_outer(const item_t& item, ::hwshqtb::gui::point_t outer) {
        return outer - global_origin(item);
    }

    ::hwshqtb::gui::point_t offset_between(const item_t& target, const item_t& source) {
        return global_origin(source) - global_origin(target);
    }
}
