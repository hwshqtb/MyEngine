/// @file im_state_store_t.cpp
/// @brief im_state_store_t: the USER-property snapshot / restore (see im_state_store_t.h).

#include "hwshqtb/ui/im_state_store_t.h"

#include <cstddef>
#include <exception>
#include <string>
#include <string_view>
#include <utility>

#include "hwshqtb/metaobject/meta_method_t.h"
#include "hwshqtb/metaobject/meta_object_t.h"
#include "hwshqtb/metaobject/meta_property_t.h"
#include "hwshqtb/metaobject/signal_blocker_t.h"

namespace hwshqtb::ui {
    namespace {
        /// @brief The class's USER property when it is state, or an invalid handle.
        /// @param meta The control's meta-object (the chain head).
        /// @return The USER property when the class declares one AND it is writable; an invalid
        ///         handle otherwise.
        /// @note The rule is read from the metadata: the USER property is the value the immediate
        ///       host's control() returns, and a writable property can be restored, so it is state.
        ///       A read-only USER property is a command result (push_button_t's clicked) and has no
        ///       state.
        ::hwshqtb::metaobject::meta_property_t state_property(
            const ::hwshqtb::metaobject::meta_object_t& meta) {
            const ::hwshqtb::metaobject::meta_property_t user = meta.user_property();
            if (!user.is_valid() || !user.is_writable()) {
                return {};
            }
            return user;
        }
    }

    void im_state_store_t::snapshot(const ::hwshqtb::metaobject::object_t& object,
                                    std::string_view id) {
        if (id.empty() || !object.is_widget()) {
            return;
        }
        const ::hwshqtb::metaobject::meta_object_t* const meta = object.meta_object();
        if (meta == nullptr) {
            return;
        }
        const ::hwshqtb::metaobject::meta_property_t state = state_property(*meta);
        if (!state.is_valid()) {
            // No USER property, or a read-only one: this class has no state at all.
            const auto found = _entries.find(id);
            if (found != _entries.end()) {
                _entries.erase(found);
            }
            return;
        }
        value_t value;
        try {
            ::hwshqtb::metaobject::any_t read = state.read(object);
            if (state.type().is<std::string_view>()) {
                value.text = std::string(read.get<std::string_view>());
                value.text_value = true;
            }
            else {
                value.value = std::move(read);
            }
        }
        catch (const std::exception&) {
            return; // a transient read failure must not throw away the earlier value
        }
        snapshot_t next;
        next.type_name = std::string(meta->qualified_class_name());
        next.value = std::move(value);
        _entries.insert_or_assign(std::string(id), std::move(next));
    }

    bool im_state_store_t::restore(::hwshqtb::metaobject::object_t& object, std::string_view id) {
        const auto found = _entries.find(id);
        if (found == _entries.end()) {
            return false;
        }
        const ::hwshqtb::metaobject::meta_object_t* const meta = object.meta_object();
        if (meta == nullptr || found->second.type_name != meta->qualified_class_name()) {
            _entries.erase(found); // the id now names another class: the old value is not its state
            return false;
        }
        const ::hwshqtb::metaobject::meta_property_t state = state_property(*meta);
        if (!state.is_valid()) {
            _entries.erase(found); // the class no longer has a restorable USER property
            return false;
        }
        const value_t& value = found->second.value;
        // Restoring is not a change the caller made: a fresh control and a reused one must emit the
        // same signals, so the write is silent.
        const ::hwshqtb::metaobject::signal_blocker_t blocked(&object);
        try {
            if (value.text_value) {
                const std::string_view text{ value.text };
                (void)state.write(object, ::hwshqtb::metaobject::any_t{ text });
            }
            else if (value.value.is_initialized()) {
                (void)state.write(object, value.value);
            }
        }
        catch (const std::exception&) {
            // The state property no longer accepts the stored value: nothing else to restore.
        }
        return true;
    }

    bool im_state_store_t::contains(std::string_view id) const noexcept {
        return _entries.find(id) != _entries.end();
    }

    bool im_state_store_t::erase(std::string_view id) {
        const auto found = _entries.find(id);
        if (found == _entries.end()) {
            return false;
        }
        _entries.erase(found);
        return true;
    }

    void im_state_store_t::clear() {
        _entries.clear();
    }

    std::size_t im_state_store_t::size() const noexcept {
        return _entries.size();
    }
}
