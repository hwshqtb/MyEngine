/// @file widget_world_t.cpp
/// @brief widget_world_t: the retained 2D world — the inherited session does the routing, the tree
///        paints itself, and this file owns the content tree (through world_t) plus the composition of
///        the window it drives.

#include "hwshqtb/ui/widget_world_t.h"

#include <cstddef>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "hwshqtb/gui/window_event_t.h"
#include "hwshqtb/metaobject/core_application.h"
#include "hwshqtb/ui/ui_event_t.h"
#include "hwshqtb/ui/widget_t.h"

namespace hwshqtb::ui {
    namespace detail {
        /// @brief The window this world creates for itself: it forwards every frame and input hook to
        ///        the world and adds nothing.
        ///
        /// It exists because a world that owns its window must still receive the hooks, and a
        /// gui::window_t cannot know about a widget tree. Nothing else lives here: the frame policy is
        /// the window's, the tree is the world's, and this class is the wire between them.
        struct tree_window_t final: ::hwshqtb::gui::window_t {
            /// @brief Create the window (see window_t's (title, size) constructor).
            /// @param title The window title.
            /// @param size The client area, in window coordinates.
            tree_window_t(std::string_view title, ::hwshqtb::gui::extent_t size):
                ::hwshqtb::gui::window_t(title, size) { }

            /// @brief The world every hook is forwarded to; wired by the world right after
            ///        construction.
            widget_world_t* world = nullptr;

        protected:
            void paint_event(::hwshqtb::gui::paint_event_t* event) override {
                if (world != nullptr) {
                    world->paint_event(event);
                }
            }

            void resize_event(::hwshqtb::gui::resize_event_t* event) override {
                if (world != nullptr) {
                    // The lifecycle events are DISPATCHED into the host event system: the world's own
                    // event() hands the payload to resize_event().
                    (void)::hwshqtb::metaobject::core_application::send_event(world, event);
                }
            }

            void input_step(const ::hwshqtb::gui::interaction_t& step) override {
                if (world != nullptr) {
                    world->dispatch_input(step);
                }
            }

            void focus_out_event(::hwshqtb::gui::focus_out_event_t* event) override {
                if (world != nullptr) {
                    (void)::hwshqtb::metaobject::core_application::send_event(world, event);
                }
            }

            void leave_event(::hwshqtb::gui::leave_event_t* event) override {
                if (world != nullptr) {
                    (void)::hwshqtb::metaobject::core_application::send_event(world, event);
                }
            }
        };
    }

    widget_world_t::widget_world_t(std::string_view title, ::hwshqtb::gui::extent_t size) {
        auto owned = std::make_unique<detail::tree_window_t>(title, size);
        // The world pointer is wired AFTER the window is fully constructed: the adapter must never
        // call back into a world whose members are still being initialised.
        owned->world = this;
        set_window(owned.get());
        _owned_window = std::move(owned);
    }

    widget_world_t::widget_world_t(::hwshqtb::gui::window_t& window):
        world_t(window) { }

    widget_world_t::~widget_world_t() {
        // The tree goes first, while the window it can reach through the request channel is alive:
        // detaching the window also stops a frame from being scheduled during the teardown.
        set_window(nullptr);
        set_root_widget(nullptr); // clears the session and deletes the tree
        // Only then is an owned window destroyed (a window the caller passed in stays the caller's).
        _owned_window.reset();
    }

    widget_t* widget_world_t::root_widget() const {
        item_t* const root = item_at(0);
        return (root != nullptr && root->is_widget()) ? static_cast<widget_t*>(root) : nullptr;
    }

    void widget_world_t::set_root_widget(widget_t* widget) {
        if (root_widget() == widget) {
            return; // already adopted: leave its geometry, request channel and session alone
        }
        // Detach the new root FIRST: one that already lives in another tree is moved here, not copied;
        // one that is a top-level item of this world merely behind another gets out of the list without
        // being destroyed. The old tree's world pointer and request channel are cleared on the detach.
        if (widget != nullptr) {
            widget->set_parent(nullptr);
        }
        // The previous content is this world's, so replacing it DESTROYS it. The entries are collected
        // first because clear_items() releases them to the caller instead of deleting them; it also
        // drops the session while every item is still alive, so the focus-lost report reaches a live
        // item.
        std::vector<item_t*> previous_items;
        previous_items.reserve(item_count());
        for (std::size_t index = 0; index < item_count(); ++index) {
            previous_items.push_back(item_at(index));
        }
        clear_items();
        for (item_t* const previous : previous_items) {
            delete previous;
        }
        if (widget == nullptr) {
            return; // nullptr removes the content: no tree, no session, no requests
        }
        // The root fills the client area: the window is the device the tree paints and hit-tests in.
        // add_item() makes it an object child of this world and installs this world as the request
        // receiver of its subtree.
        add_item(widget);
        widget->set_geometry(::hwshqtb::gui::rect_t{
            ::hwshqtb::gui::point_t{}, window_ptr()->size() });
        apply_minimum_size();
    }

    bool widget_world_t::event(::hwshqtb::metaobject::event_t* request) {
        // Dispatch only: every type is handed to the inherited world dispatch, which routes the frame
        // request, the scroll request and the lifecycle events to the handlers below.
        return world_t::event(request);
    }

    void widget_world_t::update_request_event(::hwshqtb::metaobject::update_request_event_t*) {
        widget_t* const root = root_widget();
        if (root == nullptr || window_ptr() == nullptr) {
            return; // no content or no window: there is no frame to paint
        }
        // The frame's preparation: the tree's damage becomes the window's pending damage and the frame
        // is painted NOW (QWidget::repaint). Painting synchronously here is what makes widget_t::repaint()
        // current when it returns — that request is SENT, and this handler is the whole synchronous
        // chain; the SAME handler serves a posted request (widget_t::update()), which the loop dispatches
        // later and which was already coalesced for the whole burst. One event type, two deliveries.
        // A size-constraint change is one of the things that asks for a frame (widget_t raises the
        // request through update()), so this is also where the window's floor is refreshed.
        apply_minimum_size();
        window_ptr()->set_pending_damage(root->damage());
        window_ptr()->repaint();
    }

    void widget_world_t::focus_out_event(::hwshqtb::gui::focus_out_event_t*) {
        // The pointer session of this window has ended with the focus: no later step can clear what the
        // last one set.
        end_pointer_session();
    }

    void widget_world_t::leave_event(::hwshqtb::gui::leave_event_t*) {
        // The pointer left the client area: the same end of the same session as the focus loss.
        end_pointer_session();
    }

    void widget_world_t::resize_event(::hwshqtb::gui::resize_event_t* event) {
        if (widget_t* const root = root_widget(); root != nullptr) {
            // set_geometry() requests the repaint, so the new layout is drawn without another call.
            root->set_geometry(::hwshqtb::gui::rect_t{ ::hwshqtb::gui::point_t{}, event->size() });
        }
        // An item that became invisible while it held the focus must not keep receiving keys.
        if (item_t* const focused = focus_item();
            focused != nullptr && !focused->is_visible_in_window()) {
            set_focus(nullptr);
        }
    }

    void widget_world_t::scroll_event(scroll_event_t* event) {
        // event() refuses to dispatch without a root and a window, so both are available here.
        widget_t* const root = root_widget();
        // The window moves the pixels on the device and answers the region it marked damaged: the band
        // of every shift since the last painted frame, not this step's strip. When the input outruns
        // the frames the following shift drags the strip this one exposed further into the area, so
        // only the accumulated band covers all of it.
        const ::hwshqtb::gui::region_t exposed =
            window_ptr()->scroll(event->area(), event->dx(), event->dy());
        if (exposed.is_empty()) {
            return; // nothing became stale, so there is no damage to move
        }
        // The pixels moved, so the tree's record of the same pixels moves with them; the band is
        // recorded AFTER that, because it is the damage the shift CREATED.
        root->translate_damage(event->area(), event->dx(), event->dy());
        for (const ::hwshqtb::gui::rect_t& strip : exposed.rects()) {
            root->update(strip);
        }
        // The record alone paints nothing: a frame is requested the same way every other one is.
        window_ptr()->set_pending_damage(root->damage());
        window_ptr()->update();
    }

    bool widget_world_t::dispatch_input(const ::hwshqtb::gui::interaction_t& step) {
        // The inherited session splits the raw step into the two item events and routes them; a
        // consumed step asks for the frame here as well (the window also asks for one for the step
        // itself, and update() coalesces both).
        const bool consumed = world_t::dispatch_input(step);
        if (consumed && window_ptr() != nullptr) {
            window_ptr()->update();
        }
        return consumed;
    }

    void widget_world_t::end_pointer_session() {
        // The damage the clearing recorded on the items becomes the window's pending damage, exactly
        // like the repaint request does.
        clear_input_state();
        if (widget_t* const root = root_widget(); root != nullptr && window_ptr() != nullptr) {
            window_ptr()->set_pending_damage(root->damage());
            window_ptr()->update();
        }
    }

    ::hwshqtb::gui::window_t* widget_world_t::window_ptr() const noexcept {
        return world_t::window();
    }

    void widget_world_t::apply_minimum_size() {
        widget_t* const root = root_widget();
        if (root == nullptr || window_ptr() == nullptr) {
            return;
        }
        const ::hwshqtb::gui::extent_t floor = root->minimum_size_hint();
        if (floor == _last_minimum_size) {
            return; // the window manager already has this floor: do not poke it every frame
        }
        _last_minimum_size = floor;
        window_ptr()->set_minimum_size(floor);
    }

    ::hwshqtb::gui::window_t& widget_world_t::window() noexcept {
        return *window_ptr();
    }

    const ::hwshqtb::gui::window_t& widget_world_t::window() const noexcept {
        return *window_ptr();
    }
}
