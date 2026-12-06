#ifndef HWSHQTB__UI__DETAIL__ITEM_MODEL_TEXT_H
#define HWSHQTB__UI__DETAIL__ITEM_MODEL_TEXT_H

/// @file item_model_text.h
/// @brief The DISPLAY-text extraction the item views share (internal, not installed).

#include <string>
#include <string_view>

#include "hwshqtb/metaobject/any_t.h"

namespace hwshqtb::ui::detail {
    /// @brief The text a model answered: the view itself when the any_t holds one, or a copy in @p owned.
    /// @param value The value the model answered for a role.
    /// @param owned Storage for a std::string payload; the caller keeps it alive while drawing.
    /// @return The text to draw; empty when the value holds no string at all.
    std::string_view text_of(const ::hwshqtb::metaobject::any_t& value, std::string& owned);
}

#endif
