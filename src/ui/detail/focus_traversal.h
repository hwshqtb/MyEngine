#ifndef HWSHQTB__UI__DETAIL__FOCUS_TRAVERSAL_H
#define HWSHQTB__UI__DETAIL__FOCUS_TRAVERSAL_H

/// @file focus_traversal.h
/// @brief The subtree focus query the container controls share (internal, not installed).

namespace hwshqtb::ui {
    class item_t;
}

namespace hwshqtb::ui::detail {
    /// @brief Whether any widget in the subtree rooted at @p root holds the focus visual copy.
    ///
    /// The traversal includes @p root itself and every item descendant, and it is iterative so a deep
    /// tree cannot overflow the stack. The session focus's visual copy lives on widget_t; a non-widget
    /// item (an immediate host) is a focus station but stores no flag, so it cannot report one here.
    ///
    /// @param root The subtree root to search.
    /// @return true when some widget of the subtree reports focused().
    /// @note A null @p root has no focus.
    bool subtree_has_focus(const item_t* root);
}

#endif
