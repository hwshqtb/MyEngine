#ifndef HWSHQTB__UI__IM_STATE_STORE_T_H
#define HWSHQTB__UI__IM_STATE_STORE_T_H

/// @file im_state_store_t.h
/// @brief im_state_store_t: the cross-pass property state of immediate controls, keyed by object id.

#include <cstddef>
#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>

#include "hwshqtb/metaobject/any_t.h"
#include "hwshqtb/metaobject/object_t.h"
#include "hwshqtb/metaobject/string_view_key.hpp"
#include "hwshqtb/ui/export.h"

namespace hwshqtb::ui {
    /// @brief Stores the reflected property values of immediate controls across passes, keyed by id.
    ///
    /// @par What counts as state
    /// The rule is read from the metadata, not guessed: a class's USER property is the value the
    /// immediate host's control() returns for that class, and it is state when it is WRITABLE. A
    /// writable USER property is read and written back through its setter when an object of the same
    /// id is created later; a READ-ONLY USER property is a command result (push_button_t's
    /// `clicked`), which has no setter, so there is nothing to restore. A class with no USER
    /// property, or with a read-only one, has no state and is not snapshotted at all.
    ///
    /// @par Ownership
    /// The store owns copies of the values and never points at a control. That is what makes the
    /// object pool discardable: deleting a control loses no state, and a control created later under
    /// the same id is restored to the values the last pass wrote back.
    ///
    /// @par Type changes
    /// An entry is tied to the control's class. When restore() meets an object of another class, the
    /// entry is discarded and the new object keeps its defaults.
    ///
    /// @par Values
    /// A string_view value is copied into owned text, because the view a getter returns points into
    /// the control's own storage and would dangle once the control dies. Every other value is stored
    /// as the copy the property reader produced.
    ///
    /// @par Range-clamped values
    /// A value property is restored through its setter, so a setter that clamps does so against the
    /// range the control has AT RESTORE TIME. The host restores a newly created control before the
    /// caller can install a non-default range, so a stored value outside the control's DEFAULT range
    /// is clamped to it. set_range() afterwards only clamps the value it already sees; it does not
    /// bring the out-of-range value back. A caller with a non-default range must therefore set the
    /// range and write the value every pass (the external-value model). This is the accepted
    /// contract: range bounds are layout/content inputs the producing pass supplies, not state.
    class HWSHQTB_UI_EXPORT im_state_store_t {
    public:
        /// @brief Construct an empty store.
        im_state_store_t() = default;
        /// @brief Destroy the store; the snapshots are released, no control is touched.
        ~im_state_store_t() = default;

        im_state_store_t(const im_state_store_t&) = delete;
        im_state_store_t& operator=(const im_state_store_t&) = delete;
        im_state_store_t(im_state_store_t&&) = delete;
        im_state_store_t& operator=(im_state_store_t&&) = delete;

        /// @brief Record the state of @p object under @p id, replacing an earlier snapshot of that id.
        /// @param object The control whose USER property is read.
        /// @param id The identity the state belongs to (the group-prefixed object name).
        /// @note A control whose USER property is absent or read-only records nothing and erases any
        ///       earlier entry for @p id.
        /// @note A snapshot of a control of a different class replaces the old one: the entry follows
        ///       the object that was written back last, so a type change starts from the new defaults.
        /// @note A state value that cannot be read or copied leaves the earlier entry untouched (the
        ///       failure is a property of this read, not evidence that the state is gone).
        void snapshot(const ::hwshqtb::metaobject::object_t& object, std::string_view id);

        /// @brief Write the state stored under @p id back into @p object.
        /// @param object The control whose USER property is written.
        /// @param id The identity the state belongs to.
        /// @return true when an entry existed and the object's class matched it; false when there was
        ///         no entry or the class differed (the entry is erased in the latter case).
        /// @note Signals are blocked for the duration: restoring a value is not a change the caller
        ///       made, and a freshly created control must not emit the same state signal a reused one
        ///       stays silent about.
        /// @note The write is skipped when the class's USER property no longer accepts the stored
        ///       value.
        bool restore(::hwshqtb::metaobject::object_t& object, std::string_view id);

        /// @brief Whether a snapshot is stored under @p id.
        /// @note noexcept; no allocation.
        bool contains(std::string_view id) const noexcept;

        /// @brief Forget the snapshot stored under @p id.
        /// @param id The identity to forget.
        /// @return true when an entry was removed; false when there was none.
        bool erase(std::string_view id);

        /// @brief Forget every snapshot.
        void clear();

        /// @brief The number of stored ids.
        /// @note noexcept.
        std::size_t size() const noexcept;

    private:
        /// @brief One stored property value.
        struct value_t {
            /// @brief The copied value of a property that is not string_view-valued.
            ::hwshqtb::metaobject::any_t value;
            /// @brief The owned text of a string_view-valued property.
            std::string text;
            /// @brief Whether @c text is the value (the property's type is std::string_view).
            bool text_value = false;
        };

        /// @brief One id's state value plus the class it was read from.
        struct snapshot_t {
            /// @brief The qualified class name of the control the value was read from.
            std::string type_name;
            /// @brief The one state property value.
            value_t value;
        };

        /// @brief id -> snapshot.
        std::unordered_map<std::string, snapshot_t, ::hwshqtb::metaobject::string_view_hash_t,
                           ::hwshqtb::metaobject::string_view_equal_t>
            _entries;
    };
}

#endif
