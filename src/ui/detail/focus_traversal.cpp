/// @file focus_traversal.cpp
/// @brief The subtree focus query the container controls share (see focus_traversal.h).

#include "focus_traversal.h"

#include <cstddef>
#include <vector>

#include "hwshqtb/ui/item_t.h"
#include "hwshqtb/ui/widget_t.h"

namespace hwshqtb::ui::detail {
    bool subtree_has_focus(const item_t* root) {
        if (root == nullptr) {
            return false;
        }
        std::vector<const item_t*> pending{ root };
        while (!pending.empty()) {
            const item_t* const item = pending.back();
            pending.pop_back();
            if (item->is_widget() && static_cast<const widget_t*>(item)->focused()) {
                return true;
            }
            for (std::size_t index = 0; index < item->item_count(); ++index) {
                if (const item_t* const child = item->item_at_index(index)) {
                    pending.push_back(child);
                }
            }
        }
        return false;
    }
}
