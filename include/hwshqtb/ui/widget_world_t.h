#ifndef HWSHQTB__UI__WIDGET_WORLD_T_H
#define HWSHQTB__UI__WIDGET_WORLD_T_H

/// @file widget_world_t.h
/// @brief widget_world_t: the retained 2D world — a world_t that owns a window and paints a widget
///        tree into it, so the widget layer's host and the world that drives it are one object.

#include <memory>
#include <string_view>

#include "hwshqtb/gui/geometry.h"
#include "hwshqtb/gui/interaction_t.h"
#include "hwshqtb/gui/window_t.h"
#include "hwshqtb/ui/export.h"
#include "hwshqtb/ui/world_t.h"

namespace hwshqtb::gui {
    class painter_t;
}

namespace hwshqtb::ui {
    class widget_t;

    /// @brief A world that composes its own window and whose content root is a widget tree.
    ///
    /// @par What it adds to world_t
    /// The base world owns the input session, the focus and the top-level content; this class adds the
    /// window. It creates (or borrows) a gui::window_t, forwards the frame and input hooks to the
    /// inherited world, and keeps the retained 2D optimizations a widget tree benefits from: the
    /// tree's own damage record becomes the window's pending damage, the scroll fast path moves the
    /// window's pixels, and the root's minimum size hints the window. Focus and input routing are
    /// inherited unchanged — the default single-focus policy of world_t is what a widget world uses.
    ///
    /// @par The content root is a widget
    /// set_root_widget() installs the root: the root is laid out to fill the client area, and a fresh
    /// session is ready on it. root_widget() returns that top-level item as a widget_t*.
    ///
    /// @par Two constructors
    ///  - widget_world_t(title, size) creates its own window: the internal adapter
    ///    (detail::tree_window_t) forwards paint/resize/input/focus-loss/pointer-leave to this object,
    ///    so it is a self-contained top-level widget world.
    ///  - widget_world_t(window) attaches to a window the caller owns: the caller's window subclass
    ///    forwards its own hooks to paint_event() / dispatch_input() and dispatches the lifecycle
    ///    events (resize_event_t / focus_out_event_t / leave_event_t) to this object's event().
    ///    That is how a test drives a tree over its own instrumented window.
    ///
    /// @par Repaint path
    /// The base installs this world as the root's request receiver, so a repaint request from ANY
    /// widget reaches it as an update_request_event_t: the root's damage() — the union of every item's
    /// damage, recorded up each ancestor chain — becomes window_t::pending_damage() and the frame is
    /// painted through window_t::repaint(). One event type carries both deliveries of Qt's
    /// QEvent::UpdateRequest: widget_t::update() POSTS it, so a whole burst of changes is coalesced into
    /// one request and painted once when the loop dispatches it; widget_t::repaint() SENDS it, so the
    /// same handler paints before that call returns. The widget layer never paints by itself.
    ///
    /// @par Scroll path
    /// A container that can move already-painted pixels (ui::scroll_view_t) asks for it through
    /// widget_t::notify_scroll(), which walks up to the request receiver; the scroll event shifts the
    /// window's backing surface (window_t::scroll()), damages the strips the shift uncovered in the
    /// tree and publishes the same region as pending damage.
    ///
    /// @par Who clears the input state
    /// The focus-out and leave handlers do, through the inherited clear_input_state(): the hover is
    /// the items' input-session state and the delivery cursor belongs to the session, so this class
    /// republishes the damage that clearing recorded. A window that lost the mouse (the pointer left
    /// the client area) or the focus can receive no further pointer steps.
    ///
    /// @par Ownership
    /// The root is a top-level item of the inherited world (an object child of this world), and an
    /// owned window is destroyed AFTER the tree: neither the tree nor a frame can reach a window that
    /// is already gone.
    ///
    /// @par The window
    /// The window is composed here, and window() is how a caller reaches it: this class re-exposes no
    /// window API of its own. window() returns a reference and hides the base's pointer-returning
    /// accessor; call world_t::window() on a world_t& for the pointer.
    class HWSHQTB_UI_EXPORT widget_world_t: public world_t {
    public:
        /// @brief Create a world over its own window with @p title and @p size.
        /// @param title The window title.
        /// @param size The client area, in the window coordinates a window's constructor takes. The
        ///        content root is then laid out to the DEVICE size (window_t::size()), which is the
        ///        pixel grid the tree paints and hit-tests in; the two only differ on a backend whose
        ///        pixel density is above 1.
        /// @throws std::invalid_argument when @p size is empty (from the window's constructor).
        /// @throws std::runtime_error when the platform cannot create the window.
        widget_world_t(std::string_view title, ::hwshqtb::gui::extent_t size);

        /// @brief Attach to a window the caller owns.
        /// @param window The window; the caller keeps ownership and must outlive this world. The
        ///        caller's window subclass is responsible for forwarding paint_event() /
        ///        input_step() and for dispatching the lifecycle events (resize_event_t /
        ///        focus_out_event_t / leave_event_t) to this object's event().
        explicit widget_world_t(::hwshqtb::gui::window_t& window);

        /// @brief Destroy the content tree, then the window this world created (if any).
        /// @note The tree goes first: the session clears its focus and pointer state into items that
        ///       must still be alive, and no frame may be scheduled once the window is gone. A window
        ///       the caller passed in stays the caller's.
        ~widget_world_t() override;

        widget_world_t(const widget_world_t&) = delete;
        widget_world_t& operator=(const widget_world_t&) = delete;
        widget_world_t(widget_world_t&&) = delete;
        widget_world_t& operator=(widget_world_t&&) = delete;

        /// @brief The root widget, or nullptr when no content is set.
        /// @note The content root of a widget world is a widget tree by contract; a non-widget
        ///       top-level item is not valid widget world content and is not reported here.
        widget_t* root_widget() const;

        /// @brief Adopt @p widget as the content root (destroys the previous content).
        /// @param widget The new root; nullptr removes the current content. Its geometry is set to the
        ///        window size, this world becomes its request receiver, and the session starts empty.
        void set_root_widget(widget_t* widget);

        /// @brief Route one input step the window reported into the tree.
        /// @param step The raw window step, already carrying the pixel-space pointer position and the
        ///        modifier bits; its edges belong to this step only. The inherited session SPLITS it
        ///        into the item events (gui::device_event_t / gui::input_event_t).
        /// @return true when the content consumed the step (or the session itself consumed it as a
        ///         Tab focus move).
        /// @note The window has already written the step into its input state and schedules the repaint
        ///       after this call; a consumed step asks for the frame here as well, so dispatch_input()
        ///       stays correct when a caller drives the routing without a window report.
        /// @note This is the override of world_t::dispatch_input() that adds the frame request; a call
        ///       through a world_t& runs it too, so both ways of reaching the session agree.
        bool dispatch_input(const ::hwshqtb::gui::interaction_t& step) override;

        /// @brief Receive one event from the tree or the window and dispatch it (object_t::event).
        /// @param event The event; every type is handed to the inherited world dispatch.
        /// @return true when the event belonged to this world.
        /// @note The tree top holds an object_t* to this world (item_t::set_request_receiver()), so a
        ///       frame request arrives as update_request_event_t and a scroll_event_t carries "these
        ///       pixels moved".
        /// @note The body only forwards to world_t::event(): the request, scroll and lifecycle handlers
        ///       are overridables below, so a subclass observes them there.
        bool event(::hwshqtb::metaobject::event_t* event) override;

        /// @brief The window this world composes.
        /// @note The accessor to every gui::window_t operation — title, size, visibility, damage,
        ///       screenshots, input state: this class re-exposes none of them itself.
        ::hwshqtb::gui::window_t& window() noexcept;

        /// @brief The window this world composes, read-only.
        const ::hwshqtb::gui::window_t& window() const noexcept;

    protected:
        /// @brief Handler of the scroll request: move the window's pixels and damage the exposed band.
        /// @param event The scroll request; its area is in window coordinates.
        /// @note This is the retained fast path of a widget world: the window moves the already-painted
        ///       pixels, the tree's damage record moves with them, and the uncovered strips are recorded
        ///       and scheduled as the next frame.
        /// @note Hidden from the meta-info: an internal tree hook, not scriptable API.
        [[= ::hwshqtb::metaobject::make_hidden()]]
        void scroll_event(scroll_event_t* event) override;

        /// @brief A repaint request arrived: publish the root's damage and paint the frame NOW.
        /// @param event The repaint request; it carries no payload.
        /// @note This is the handler of update_request_event_t, the ONE request type of both deliveries:
        ///       a posted one (widget_t::update(), coalesced) is dispatched by the loop, a sent one
        ///       (widget_t::repaint()) is dispatched inside that call. The frame is painted
        ///       synchronously (window_t::repaint()), which is what makes repaint() return with the
        ///       pixels current; the posted path reaches the same handler when its turn comes.
        /// @note Also refreshes the window's minimum size: a size-constraint change asks for a frame
        ///       through update(), so this is the natural refresh point.
        /// @note Hidden from the meta-info: an internal tree hook, not scriptable API.
        [[= ::hwshqtb::metaobject::make_hidden()]]
        void update_request_event(::hwshqtb::metaobject::update_request_event_t* event) override;

        /// @brief The window lost the keyboard focus: end the pointer session.
        /// @param event The focus-out event; it carries no payload.
        /// @note Runs the inherited clear_input_state() and republishes the damage the clearing
        ///       recorded, exactly like a repaint request does.
        /// @note Hidden from the meta-info: an internal tree hook, not scriptable API.
        [[= ::hwshqtb::metaobject::make_hidden()]]
        void focus_out_event(::hwshqtb::gui::focus_out_event_t* event) override;

        /// @brief The pointer left the client area: end the pointer session.
        /// @param event The leave event; it carries no payload.
        /// @note The same end of the same session as a focus loss.
        /// @note Hidden from the meta-info: an internal tree hook, not scriptable API.
        [[= ::hwshqtb::metaobject::make_hidden()]]
        void leave_event(::hwshqtb::gui::leave_event_t* event) override;

        /// @brief The client area was resized: re-place the root and drop a focus that became invisible.
        /// @param event The resize event; event->size() is the new client-area extent.
        /// @note set_geometry() requests the repaint, so the new layout is drawn without another call.
        /// @note Hidden from the meta-info: an internal tree hook, not scriptable API.
        [[= ::hwshqtb::metaobject::make_hidden()]]
        void resize_event(::hwshqtb::gui::resize_event_t* event) override;

    private:
        /// @brief The pointer session of this window has ended: drop the input state and republish the
        ///        damage the clearing recorded.
        /// @note The damage the clearing recorded on the items becomes the window's pending damage,
        ///       exactly like a repaint request does.
        void end_pointer_session();

        /// @brief The window this world borrows or owns, as the base records it; never null here.
        ::hwshqtb::gui::window_t* window_ptr() const noexcept;

        /// @brief Push the tree's minimum size onto the window, so the user cannot shrink below it.
        /// @note The floor is the ROOT's minimum_size_hint(): a container derives it from its item
        ///       children, so a label that cannot fit its text stops the whole window from being
        ///       squeezed into overlapping text.
        /// @note Called when the tree is adopted and on every frame request — a size-constraint change
        ///       asks for a frame through update(), so that is the natural refresh point.
        void apply_minimum_size();

        /// @brief The window this world created, when it did; destroyed after the tree.
        std::unique_ptr<::hwshqtb::gui::window_t> _owned_window;
        /// @brief The last floor pushed to the window, so an unchanged one is not re-sent.
        ::hwshqtb::gui::extent_t _last_minimum_size{};
    };
}

#endif
