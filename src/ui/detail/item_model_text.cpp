/// @file item_model_text.cpp
/// @brief The DISPLAY-text extraction the item views share (see item_model_text.h).

#include "item_model_text.h"

namespace hwshqtb::ui::detail {
    std::string_view text_of(const ::hwshqtb::metaobject::any_t& value, std::string& owned) {
        if (!value.is_initialized()) {
            return {};
        }
        if (value.is<std::string_view>()) {
            return value.get<std::string_view>();
        }
        if (value.is<std::string>()) {
            owned = value.get<std::string>();
            return owned;
        }
        return {};
    }
}
