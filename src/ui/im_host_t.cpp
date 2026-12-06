/// @file im_host_t.cpp
/// @brief im_host_t: the per-pass replay, the control pool and the group stack (see im_host_t.h).

#include "hwshqtb/ui/im_host_t.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "detail/coordinate_mapping.h"
#include "hwshqtb/gui/interaction_t.h"
#include "hwshqtb/gui/painter_t.h"
#include "hwshqtb/metaobject/core_application.h"
#include "hwshqtb/metaobject/log.h"
#include "hwshqtb/metaobject/meta_object_t.h"
#include "hwshqtb/metaobject/meta_property_t.h"
#include "hwshqtb/metaobject/object_pointer_t.h"
#include "hwshqtb/metaobject/object_t.h"
#include "hwshqtb/ui/group_stack_t.h"
#include "hwshqtb/ui/im_object_pool_t.h"
#include "hwshqtb/ui/im_pass_t.h"
#include "hwshqtb/ui/im_state_store_t.h"
#include "hwshqtb/ui/widget_t.h"
#include "hwshqtb/ui/world_t.h"

namespace hwshqtb::ui {
    namespace {
        /// @brief The log category of the ui layer's immediate host.
        /// @note Non-const on purpose: the category registers itself with the filter registry, and an
        ///       installed category filter receives a MUTABLE reference (it adjusts the levels).
        ::hwshqtb::metaobject::log_category_t log_ui("hwshqtb.ui");
    }

    im_host_t::im_host_t() {
        _pass.groups().reset(rect().width());
    }

    im_host_t::~im_host_t() = default;

    bool im_host_t::is_control(const widget_t& control) const noexcept {
        if (_pool.contains(control)) {
            return true;
        }
        for (const auto& entry : _volatile) {
            if (entry.second.data() == &control) {
                return true;
            }
        }
        return false;
    }

    bool im_host_t::is_control_item(const item_t* item) const noexcept {
        return item != nullptr && item->is_widget() && is_control(*static_cast<const widget_t*>(item));
    }

    world_t* im_host_t::nearest_world() const {
        return world(); // the pointer the item hooks maintain; no parent-chain walk needed
    }

    widget_t* im_host_t::inner_focus() const noexcept {
        widget_t* focused = nullptr;
        for_each_control([&focused](std::string_view, ::hwshqtb::metaobject::object_t& object) {
            if (focused != nullptr || !object.is_widget()) {
                return;
            }
            auto* const control = static_cast<widget_t*>(&object);
            if (control->focused()) {
                focused = control;
            }
        });
        return focused;
    }

    widget_t* im_host_t::captured_control() const noexcept {
        return _active.data(); // the host's own delivery cursor: O(1), no scan, no item-state mirror
    }

    void im_host_t::sync_inner_focus(widget_t* next) {
        // Clear every control except the target first: a real change fires focus_out before
        // focus_in, and a stray second holder cannot survive. The controls' focused() is the one
        // store; there is no member to keep in step. The host reports the move by DISPATCHING the
        // focused_event_t, so the control's own event handler is the only state writer.
        std::vector<widget_t*> losing;
        for_each_control([next, &losing](std::string_view, ::hwshqtb::metaobject::object_t& object) {
            if (!object.is_widget()) {
                return;
            }
            auto* const control = static_cast<widget_t*>(&object);
            if (control != next && control->focused()) {
                losing.push_back(control);
            }
        });
        for (widget_t* const control : losing) {
            focused_event_t event{ false };
            (void)::hwshqtb::metaobject::core_application::send_event(control, &event);
        }
        if (next != nullptr && !next->focused()) {
            focused_event_t event{ true };
            (void)::hwshqtb::metaobject::core_application::send_event(next, &event);
        }
    }

    void im_host_t::observe_inner_focus() {
        std::string focused_id;
        widget_t* focused = nullptr;
        for_each_control([&focused_id, &focused](std::string_view id, ::hwshqtb::metaobject::object_t& object) {
            if (focused == nullptr && object.is_widget()
                && static_cast<widget_t*>(&object)->focused()) {
                focused = static_cast<widget_t*>(&object);
                focused_id = std::string(id);
            }
        });
        if (!focused_id.empty() || live_control(_inner_focus_id)) {
            // A live control that no longer holds the focus means the focus really moved away; a
            // remembered id whose control is gone is kept for the rebuild.
            _inner_focus_id = std::move(focused_id);
            _inner_focus = focused;
        }
    }

    void im_host_t::reapply_inner_focus() {
        if (_inner_focus_id.empty() || _inner_focus.data() != nullptr) {
            // Nothing to re-apply, or the remembered object still exists: a live object that lost the
            // focus lost it for a reason, and re-focusing it here would fight the focus authority.
            return;
        }
        widget_t* rebuilt = nullptr;
        for_each_control([this, &rebuilt](std::string_view id, ::hwshqtb::metaobject::object_t& object) {
            if (rebuilt == nullptr && id == _inner_focus_id && object.is_widget()) {
                rebuilt = static_cast<widget_t*>(&object);
            }
        });
        if (rebuilt == nullptr || rebuilt->focused() || !rebuilt->is_focusable()) {
            return;
        }
        world_t* const world = nearest_world();
        if (world == nullptr) {
            // No world above: the host is the inner authority and restores the presentation copy
            // through the event the widget layer writes it from.
            focused_event_t event{ true };
            (void)::hwshqtb::metaobject::core_application::send_event(rebuilt, &event);
            return;
        }
        // The world is the ONLY focus authority. The remembered inner focus is older than any world
        // focus decision, so it is restored only while nothing contradicts it: the world has no focus
        // at all (the public request re-applies it), or the world focus IS this host (the outer level
        // is already in place and the host restores its own second level). A world focus on any other
        // item is newer and wins, so the rebuilt control stays unfocused — never two focused controls.
        if (world->focus_item() == nullptr) {
            rebuilt->set_focused(true);
        }
        else if (world->focus_item() == this) {
            focused_event_t event{ true };
            (void)::hwshqtb::metaobject::core_application::send_event(rebuilt, &event);
        }
    }

    void im_host_t::focused_event(focused_event_t* event) {
        if (event->has_focus()) {
            return;
        }
        // A world focus that moved INTO one of this host's controls is not a loss of the inner level:
        // that control becomes the inner focus (and every other one is cleared), so the two levels
        // mirror each other instead of showing two focus rings at once. The world reports the gained
        // focus to that control itself, so this only clears the controls that no longer hold it.
        if (world_t* const world = nearest_world(); world != nullptr
            && is_control_item(world->focus_item())) {
            widget_t* const keep = static_cast<widget_t*>(world->focus_item());
            std::vector<widget_t*> losing;
            for_each_control([keep, &losing](std::string_view, ::hwshqtb::metaobject::object_t& object) {
                if (!object.is_widget()) {
                    return;
                }
                auto* const control = static_cast<widget_t*>(&object);
                if (control != keep && control->focused()) {
                    losing.push_back(control);
                }
            });
            for (widget_t* const control : losing) {
                focused_event_t lost{ false };
                (void)::hwshqtb::metaobject::core_application::send_event(control, &lost);
            }
            return;
        }
        sync_inner_focus(nullptr); // the whole inner level loses the focus with the host
    }

    void im_host_t::geometry_event(geometry_event_t*) {
        _pass.groups().set_root_width(rect().width()); // a group keeps its own fixed width
    }

    void im_host_t::visible_event(visible_event_t* event) {
        if (!event->visible()) {
            _pass.clear_input(); // a hidden host paints no pass, so the batch is dropped
        }
    }

    void im_host_t::enabled_event(enabled_event_t* event) {
        if (!event->enabled()) {
            _pass.clear_input(); // a disabled host must not replay a batch collected before it
        }
    }

    std::string im_host_t::key_of(std::string_view object_name) const {
        return _pass.groups().key_of(object_name);
    }

    std::vector<widget_t*> im_host_t::focus_chain() const {
        const auto& previous = _pass.previous();
        std::vector<widget_t*> chain;
        chain.reserve(previous.size());
        for (const auto& guard : previous) {
            widget_t* const control = guard.data();
            if (control != nullptr && is_control(*control) && control->is_focusable()) {
                chain.push_back(control);
            }
        }
        return chain;
    }

    widget_t* im_host_t::tab_target(bool backwards, const std::vector<widget_t*>& chain) const {
        if (chain.empty()) {
            return nullptr;
        }
        widget_t* const current = inner_focus();
        if (current == nullptr) {
            return backwards ? chain.back() : chain.front();
        }
        const auto found = std::find(chain.begin(), chain.end(), current);
        if (found == chain.end()) {
            return backwards ? chain.back() : chain.front(); // stale focus: enter at the near end
        }
        const std::size_t index = static_cast<std::size_t>(found - chain.begin());
        if (backwards) {
            return index == 0 ? nullptr : chain[index - 1];
        }
        return index + 1 < chain.size() ? chain[index + 1] : nullptr;
    }

    bool im_host_t::accepts_key(const ::hwshqtb::gui::input_t& in) const {
        if (in.key == ::hwshqtb::gui::interaction_t::tab_key) {
            if (!in.key_pressed) {
                return false; // a Tab release performs no move
            }
            const bool backwards =
                ::hwshqtb::gui::has_modifier(in.modifiers, ::hwshqtb::gui::modifier_flag::SHIFT);
            return tab_target(backwards, focus_chain()) != nullptr;
        }
        widget_t* const focused = inner_focus();
        return focused != nullptr && focused->is_focusable();
    }

    void im_host_t::handle_tab() {
        bool tab = false;
        bool backwards = false;
        for (std::size_t index = 0; index < _pass.input_count();) {
            const im_pass_t::step_t& step = _pass.input(index);
            if (step.device || step.input.key != ::hwshqtb::gui::interaction_t::tab_key) {
                ++index;
                continue; // only Tab steps are the host's to eat
            }
            if (step.input.key_pressed) {
                tab = true;
                backwards = ::hwshqtb::gui::has_modifier(step.input.modifiers,
                                                         ::hwshqtb::gui::modifier_flag::SHIFT);
            }
            _pass.erase_input(index);
        }
        if (!tab) {
            return;
        }
        if (widget_t* const next = tab_target(backwards, focus_chain())) {
            sync_inner_focus(next);
        }
    }

    ::hwshqtb::gui::pointer_t im_host_t::settle_pointer(
        const widget_t& control, ::hwshqtb::gui::point_t group_origin) const {
        ::hwshqtb::gui::pointer_t pointer;
        pointer.position = _pass.last_mouse() - group_origin - control.geometry().top_left();
        pointer.buttons = _pass.last_buttons();
        pointer.modifiers = _pass.last_modifiers();
        return pointer;
    }

    ::hwshqtb::gui::pointer_t im_host_t::make_pointer(
        const widget_t& control, ::hwshqtb::gui::point_t group_origin, im_pass_t::step_t& step) {
        const ::hwshqtb::gui::pointer_t& event = step.pointer;
        ::hwshqtb::gui::pointer_t in;
        in.position = event.position - group_origin - control.geometry().top_left();
        const bool inside = control.rect().contains(in.position);
        const bool first = inside && !step.claimed;
        if (inside) {
            step.claimed = true; // first visited control under the pointer wins the step
        }
        widget_t* const captured = captured_control();
        in.buttons = (captured == nullptr || captured == &control)
            ? event.buttons
            : ::hwshqtb::gui::mouse_button_t{};
        in.button = event.button;
        in.modifiers = event.modifiers;
        in.pressed = first && captured == nullptr && event.pressed;
        in.released = (captured == &control || (captured == nullptr && first)) && event.released;
        return in;
    }

    ::hwshqtb::gui::input_t im_host_t::make_input(const widget_t& control,
                                                  ::hwshqtb::gui::point_t group_origin,
                                                  im_pass_t::step_t& step) {
        const ::hwshqtb::gui::input_t& event = step.input;
        ::hwshqtb::gui::input_t in;
        in.modifiers = event.modifiers;
        if (event.key != 0 || !event.text_input.empty()) {
            // Keys belong to the inner focus only. Committed text is delivered to every control (the
            // control's own focused()/read-only gate is the filter), exactly like the retained path's
            // text delivery; the host does not duplicate that control policy here.
            if (inner_focus() == &control) {
                in.key = event.key;
                in.key_pressed = event.key_pressed;
                in.key_released = event.key_released;
            }
            in.text_input = event.text_input;
            return in;
        }
        if (event.wheel.x() != 0 || event.wheel.y() != 0) {
            // The wheel payload has no position: the last delivered pointer level answers "under
            // which control", with the same first-claim rule the pointer steps use.
            const ::hwshqtb::gui::point_t local =
                _pass.last_mouse() - group_origin - control.geometry().top_left();
            if (control.rect().contains(local) && !step.claimed) {
                step.claimed = true;
                in.wheel = event.wheel;
            }
            return in;
        }
        return in; // a bare modifier step carries nothing for a control (defensive)
    }

    void im_host_t::mirror_pointer_state(widget_t& control, bool inside) {
        // The presentation state is what a second output paints from, so the host's inner hover is
        // mirrored through the event the widget layer owns: the control's hovered_event() is the one
        // state writer, and an event makes an override run as well as the default state write.
        hovered_event_t event{ inside };
        (void)::hwshqtb::metaobject::core_application::send_event(&control, &event);
    }

    ::hwshqtb::gui::rect_t im_host_t::degenerate_geometry(const widget_t& control) const {
        const group_stack_t::layer_t& current = _pass.groups().layer();
        return ::hwshqtb::gui::rect_t{ current.cursor.x(), current.cursor.y(), current.width,
                                        std::max(1, control.size_hint().height()) };
    }

    widget_t* im_host_t::acquire(std::string_view type_name, std::string_view object_name) {
        if (object_name.empty()) {
            HWSHQTB_LOG_RAW(log_ui, ::hwshqtb::metaobject::log_level_enum::WARNING,
                "ui::im_host_t: object_name must not be empty; no control was created");
            return nullptr;
        }
        const std::string key = key_of(object_name);
        const bool is_new = !live_control(key);
        if (is_new) {
            _layout.erase(key); // no live control: its layout facts are stale (a dead id starts over)
        }

        auto create = [this, type_name, &key]() -> ::hwshqtb::metaobject::object_t* {
            ::hwshqtb::metaobject::object_t* const created =
                ::hwshqtb::metaobject::object_t::create(type_name, this);
            if (created == nullptr) {
                return nullptr; // create() logged the reason (unknown name / not constructible)
            }
            if (!created->is_widget()) {
                HWSHQTB_LOG_RAW(log_ui, ::hwshqtb::metaobject::log_level_enum::WARNING,
                    "ui::im_host_t: '" + std::string(type_name)
                        + "' is not a widget; the created object was deleted");
                delete created;
                return nullptr;
            }
            auto* const control = static_cast<widget_t*>(created);
            control->set_object_name(key);
            control->set_geometry(degenerate_geometry(*control));
            return control;
        };

        ::hwshqtb::metaobject::object_t* object = nullptr;
        if (_reuse) {
            object = _pool.take(key, _pass_count, create);
        }
        else {
            const auto found = _volatile.find(key);
            if (found != _volatile.end()) {
                object = found->second.data();
            }
            else {
                object = create();
                if (object != nullptr) {
                    _volatile.emplace(key, static_cast<widget_t*>(object));
                }
            }
        }
        if (object == nullptr) {
            _layout.erase(key); // a failed creation leaves no layout facts either
            return nullptr;
        }

        auto [layout, inserted] = _layout.try_emplace(key);
        if (inserted) {
            layout->second.type_name = std::string(type_name);
        }
        else if (layout->second.type_name != type_name) {
            HWSHQTB_LOG_RAW(log_ui, ::hwshqtb::metaobject::log_level_enum::WARNING,
                "ui::im_host_t: object_name '" + key + "' already names a '"
                    + layout->second.type_name + "'; keeping the first type (requested '"
                    + std::string(type_name) + "')");
        }
        // Seed a NEW object from the store. An object that already exists keeps its state, including
        // a write its caller made between passes: that is the state the store would hand back anyway,
        // and overwriting it would silently undo the caller's change.
        if (is_new) {
            _store.restore(*object, key);
        }
        (void)_pass.note_access(key, *static_cast<widget_t*>(object));
        return static_cast<widget_t*>(object);
    }

    void im_host_t::paint_event(paint_event_t* event) {
        if (!visible()) {
            _pass.clear_input(); // nothing was painted, so nothing may stay queued
            return;
        }
        // A control that stopped being focusable must not keep the inner focus (one focus_out).
        if (widget_t* const focused = inner_focus();
            focused != nullptr && !focused->is_focusable()) {
            sync_inner_focus(nullptr);
        }

        handle_tab();

        // The painter and the damage arrive in THIS host's coordinates: the parent's dispatch already
        // translated the painter to the host origin, clipped it to rect() and converted the damage, so
        // this pass needs no localisation (and therefore no matching restore).
        ++_pass_count;
        _pass.begin(rect().width());
        _painter = &event->painter();
        if (_handler) {
            _handler(*this);
        }
        _painter = nullptr;

        // A control the pool rebuilt lost its focused() flag with the old object: re-apply the inner
        // focus the host remembered, then record which control holds it after this pass.
        reapply_inner_focus();
        observe_inner_focus();

        write_back(); // one snapshot per acquired control, while the objects are still alive
        if (!_reuse) {
            drop_volatile_controls(); // reuse is off: the pass's objects go away, their state stays
        }
        _pass.end();
        if (_collect_enabled) {
            collect(_collect_max);
        }
        // The host owns no damage record: it is an item_t, not a widget — it only drives the user's
        // process and paints the controls that process acquires, so there is nothing of its own to clear.
    }

    im_host_t* im_host_t::hit(const ::hwshqtb::gui::ray_t& ray) const {
        if (!visible() || !enabled()) {
            return nullptr;
        }
        // A host is a leaf: its controls are not items of the parent's tree.
        return rect().contains(ray.pixel_origin()) ? const_cast<im_host_t*>(this) : nullptr;
    }

    void im_host_t::device_event(::hwshqtb::gui::device_event_t* event) {
        if (!visible() || !enabled()) {
            return;
        }
        // I1: collect only, no control state is touched here. The batch is replayed by the host's own
        // paint pass, so a consumed step has to make sure that pass happens: a partial repaint would
        // otherwise skip the frame (nothing else was damaged) and the collected click would never
        // reach its control.
        _pass.record_pointer(event->pointer());
        _pass.push_pointer(event->pointer());
        request_frame();
        event->accept();
    }

    void im_host_t::input_event(::hwshqtb::gui::input_event_t* event) {
        if (!visible() || !enabled()) {
            return;
        }
        const ::hwshqtb::gui::input_t& in = event->input();
        if (in.key != 0) {
            // I1: the decision is a PURE QUERY of the previous pass's focusable chain. A key the host
            // cannot act on is not collected at all, so the world keeps it (that is how Tab falls
            // back when the host's own chain ends). Committed text is collected unconditionally: it is
            // not a key, and the control it is replayed to applies its own focus/read-only gate.
            if (!accepts_key(in)) {
                return;
            }
        }
        _pass.push_input(in);
        request_frame();
        event->accept();
    }

    void im_host_t::set_frame_handler(std::function<void(im_host_t&)> handler) {
        _handler = std::move(handler);
    }

    void im_host_t::request_frame() {
        for (::hwshqtb::metaobject::object_t* current = parent(); current != nullptr;
             current = current->parent()) {
            if (current->is_widget()) {
                auto* const widget = static_cast<widget_t*>(current);
                // Damage the HOST's rectangle only, in the widget's coordinates: the request is about
                // this host, while widget_t::update() would claim the widget's whole client area.
                const ::hwshqtb::gui::point_t offset =
                    detail::offset_between(*widget, *this);
                widget->update(rect().translated(offset));
                return;
            }
        }
    }

    std::uint64_t im_host_t::pass() const noexcept {
        return _pass_count;
    }

    ::hwshqtb::metaobject::any_t im_host_t::control(std::string_view type_name,
                                                    std::string_view object_name) {
        widget_t* const control = acquire(type_name, object_name);
        if (control == nullptr) {
            return ::hwshqtb::metaobject::any_t{};
        }
        const std::string key = key_of(object_name);
        layout_entry_t& layout = _layout.find(key)->second;
        layout.group_origin = _pass.groups().layer().origin;

        // Place the control (I3). set_geometry() requests a repaint on every call, so it runs only on a
        // real move: a control whose row did not change must not damage itself and its ancestors on an
        // idle pass, or the host would report damage forever and schedule a frame every pass.
        ::hwshqtb::gui::rect_t target = alloc_row(std::max(1, control->effective_size_hint().height()));
        if (control->has_fixed_size()) {
            // The host is a layout too: a fixed control keeps BOTH axes at the row origin.
            const ::hwshqtb::gui::extent_t fixed = control->fixed_size();
            target = ::hwshqtb::gui::rect_t{ target.x(), target.y(), fixed.width(), fixed.height() };
        }
        if (!(control->geometry() == target)) {
            control->set_geometry(target);
        }

        // A pass with no collected event still has to settle the control's frame value (the retained
        // path delivers the steps as they arrive). A pass with events replays ONLY the batch, so the
        // delivered call sequence is exactly the world's.
        if (_pass.input_count() == 0) {
            const ::hwshqtb::gui::pointer_t settled =
                settle_pointer(*control, layout.group_origin);
            const bool inside = control->rect().contains(settled.position);
            ::hwshqtb::gui::device_event_t step{ settled };
            (void)::hwshqtb::metaobject::core_application::send_event(control, &step);
            mirror_pointer_state(*control, inside);
        }
        for (std::size_t index = 0; index < _pass.input_count(); ++index) {
            im_pass_t::step_t& pending = _pass.input(index);
            if (pending.device) {
                const bool claimed_before = pending.claimed;
                const ::hwshqtb::gui::pointer_t in =
                    make_pointer(*control, layout.group_origin, pending);
                const bool inside = control->rect().contains(in.position);
                // The press edge moves the inner focus BEFORE the control's own device_event(), so the
                // control already sees focused() == true in this same pass. sync_inner_focus() stays
                // the ONE writer of the inner focus; a press on a control that cannot take click focus
                // changes nothing.
                if (in.pressed && accepts_click_focus(*control)) {
                    sync_inner_focus(control);
                }
                ::hwshqtb::gui::device_event_t step{ in };
                (void)::hwshqtb::metaobject::core_application::send_event(control, &step);
                const bool consumed = step.is_accepted();
                // The HOST owns the inner delivery cursor (the item layer keeps no capture state): a
                // press the control CONSUMED points it at that control, and the release gives it back.
                // The control derives its own pressed appearance from the step it consumed.
                if (in.pressed && consumed) {
                    _active = control;
                }
                if (in.released && captured_control() == control) {
                    _active.clear();
                }
                // The host's inner hover is mirrored into the control's WIDGET state before it is
                // painted, so every output paints the state the host actually acted on. A control
                // whose step was already claimed by an earlier sibling was under the pointer but did
                // not win it, so it is not hovered for this step.
                mirror_pointer_state(*control, inside && !claimed_before);
            }
            else {
                const ::hwshqtb::gui::input_t in = make_input(*control, layout.group_origin, pending);
                ::hwshqtb::gui::input_event_t step{ in };
                (void)::hwshqtb::metaobject::core_application::send_event(control, &step);
            }
        }

        if (_painter != nullptr) {
            // I2: consumption and paint are back to back. The control is painted through the
            // composition entry, which localises the painter to the control, dispatches its paint
            // event and clears the control's damage record — exactly the pass a retained parent's
            // send_paint() produces for its item child.
            paint_tree(*control, *_painter, ::hwshqtb::gui::region_t{ _painter->clip_rect() });
        }
        _pass.visit(*control);

        // The control's value: the class's USER property. A control WITHOUT one still ran this pass,
        // so it answers the valid, declared-only void any_t ("driven, nothing to report") — that is a
        // success. Only acquire()'s failures above are the invalid, default-constructed state.
        const ::hwshqtb::metaobject::meta_property_t user = control->meta_object()->user_property();
        if (!user.is_valid()) {
            return ::hwshqtb::metaobject::any_t(
                ::hwshqtb::metaobject::meta_type_t::from_type<void>());
        }
        return user.read(*control);
    }

    widget_t* im_host_t::widget(std::string_view type_name, std::string_view object_name) {
        return acquire(type_name, object_name);
    }

    void im_host_t::collect(std::uint32_t max_idle_passes) {
        widget_t* const focused = inner_focus();
        // Persist what the live controls hold before the sweep.
        snapshot_controls();
        const std::vector<::hwshqtb::metaobject::object_t*> dropped =
            _pool.collect(_pass_count, max_idle_passes);
        for (::hwshqtb::metaobject::object_t* const object : dropped) {
            if (object == focused) {
                // The focused control is going away: one focus_out before the delete, exactly like a
                // real focus change (the pool has already dropped the row, so this is the one writer
                // that must finish the visual focus copy first).
                focused_event_t event{ false };
                (void)::hwshqtb::metaobject::core_application::send_event(object, &event);
            }
            // Capture needs no equivalent step: the delivery cursor is a guarded pointer, so it turns
            // null by itself when the control it points at is deleted.
            delete object; // the object detaches itself from this host; its state stays in the store
        }
        for (auto current = _layout.begin(); current != _layout.end();) {
            if (!live_control(current->first)) {
                current = _layout.erase(current); // the control is gone: its layout facts go with it
            }
            else {
                ++current;
            }
        }
    }

    bool im_host_t::live_control(std::string_view id) const {
        if (_pool.find(id) != nullptr) {
            return true;
        }
        const auto found = _volatile.find(std::string(id));
        return found != _volatile.end() && found->second.data() != nullptr;
    }

    void im_host_t::snapshot_controls() {
        for_each_control([this](std::string_view id, ::hwshqtb::metaobject::object_t& object) {
            _store.snapshot(object, id);
        });
    }

    void im_host_t::write_back() {
        for (const im_pass_t::access_t& access : _pass.accesses()) {
            widget_t* const control = access.control.data();
            if (control != nullptr) {
                _store.snapshot(*control, access.id);
            }
        }
    }

    void im_host_t::drop_volatile_controls() {
        for (auto& [id, control] : _volatile) {
            widget_t* const object = control.data();
            if (object != nullptr) {
                if (object->focused()) {
                    focused_event_t event{ false }; // one focus_out, like collect()
                    (void)::hwshqtb::metaobject::core_application::send_event(object, &event);
                }
                delete object;
            }
            _layout.erase(id); // a per-pass object leaves no layout facts behind either
        }
        _volatile.clear();
    }

    void im_host_t::drop_all_controls() {
        std::vector<::hwshqtb::metaobject::object_t*> controls;
        for_each_control([&controls](std::string_view, ::hwshqtb::metaobject::object_t& object) {
            controls.push_back(&object);
        });
        for (::hwshqtb::metaobject::object_t* const object : controls) {
            if (object->is_widget() && static_cast<widget_t*>(object)->focused()) {
                focused_event_t event{ false };
                (void)::hwshqtb::metaobject::core_application::send_event(object, &event);
            }
            delete object;
        }
        _pool.clear();
        _volatile.clear();
        _layout.clear();
    }

    void im_host_t::set_reuse_enabled(bool enabled) {
        if (_reuse == enabled) {
            return;
        }
        if (_pass.active()) {
            HWSHQTB_LOG_RAW(log_ui, ::hwshqtb::metaobject::log_level_enum::WARNING,
                "ui::im_host_t: set_reuse_enabled() must not be called from the frame handler; "
                "the request was ignored");
            return;
        }
        // Persist first, then discard the objects: the state is what the next pass restores, so the
        // mode change itself is invisible.
        snapshot_controls();
        drop_all_controls();
        _reuse = enabled;
    }

    bool im_host_t::reuse_enabled() const noexcept {
        return _reuse;
    }

    void im_host_t::set_cursor(::hwshqtb::gui::point_t cursor) {
        _pass.groups().set_cursor(cursor);
    }

    ::hwshqtb::gui::point_t im_host_t::cursor() const noexcept {
        return _pass.groups().cursor();
    }

    ::hwshqtb::gui::rect_t im_host_t::alloc_row(int height) {
        return _pass.groups().alloc_row(height);
    }

    void im_host_t::begin_group(::hwshqtb::gui::rect_t area, std::string_view id_prefix) {
        if (_painter == nullptr) {
            return; // groups exist only inside the frame handler, where the painter is valid
        }
        _painter->save();
        // Clip first, in the parent layer's coordinates, then move to the group origin: set_clip()
        // interprets the rectangle in the CURRENT transform, so clipping after the translation would
        // offset the rectangle twice.
        _painter->set_clip(area);
        _painter->translate(area.top_left());
        _pass.groups().begin_group(area, id_prefix);
    }

    void im_host_t::end_group() {
        if (!_pass.groups().end_group()) {
            return; // the host's own layer cannot be popped
        }
        if (_painter != nullptr) {
            _painter->restore(); // balances begin_group()'s save()
        }
    }

    META_OBJECT(im_host_t);
}
