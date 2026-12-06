// Item input state: the HOVER presentation state lives on the WIDGET, so the ONE input session
// reports a change and every output reads the same value back. A press/release is an input EDGE, not
// item state: the pointer payload (gui::pointer_t) already carries it to the delivery target, and
// each input session keeps the one delivery cursor it needs (world_t::_pointer,
// ui::im_host_t::_active). A control that paints a "down" look derives it from the step it consumed.
//
// The acceptance criteria as executable checks:
//  1. hover: set_hovered() is the STATE write (state, signal, repaint) and a hovered_event_t is the
//     AUTHORITY's report (its handler routes it into set_hovered()); the same value again records NO
//     damage and fires nothing; false clears it the same way;
//  2. the press/release edges reach the delivery target inside the step, and the implicit grab points
//     the world's delivery cursor at it: a move far outside still reaches it and the release clears
//     the cursor;
//  3. hover migration: moving from A to B clears A and sets B, and leaving the tree clears the last;
//  4. disabled / not-visible widgets never enter hover, neither directly nor through the world;
//  5. a control derives its OWN down appearance from the step it consumed: push_button_t paints the
//     pressed look exactly while the press it consumed is held (no framework press state);
//  6. the immediate host mirrors its inner hover into the control's widget state by dispatching a
//     hovered_event_t, and keeps the pointer delivery cursor itself (a consumed press takes it, the
//     release gives it back);
//  6b. ending the session (the pointer left the window / the window lost the focus) delivers one
//     synthetic release to the captured item, so the inner host forgets its cursor and the next press
//     is delivered; without a session end the grab keeps suppressing the second press;
//  6c. dispatch_input() is one virtual landing point: a call through world_t& runs the widget world's
//     override, so the two ways of naming the object agree;
//  7. the window adapter clears the hover when the mouse leaves the window (the real native
//     filter, SDL's dummy video driver — the same setup the damage test uses);
//  8. a NaN / +-inf / +-1e30 pointer coordinate reaches the input state as a DEFINITE point (the
//     window saturates instead of casting the float, which would be undefined behaviour), while a
//     legitimate coordinate keeps its pixel;
//  9. the window adapter enables the platform text input while the window has the keyboard focus and
//     disables it on focus loss, hide() and close(); SDL_TextInputActive() is the witness, so the
//     check fails if the SDL_StartTextInput() call is removed.
//
// Everything is offscreen; sections 7, 8 and 9 are the only ones that create a window, under SDL's
// dummy video driver.

#include <cstdio>
#include <limits>
#include <string_view>

#include <SDL3/SDL.h>

#include "hwshqtb/gui/geometry.h"
#include "hwshqtb/gui/gui_application_t.h"
#include "hwshqtb/gui/image_t.h"
#include "hwshqtb/gui/interaction_t.h"
#include "hwshqtb/gui/offscreen_window_t.h"
#include "hwshqtb/gui/painter_t.h"
#include "hwshqtb/metaobject/core_application.h"
#include "hwshqtb/metaobject/event_dispatcher_t.h"
#include "hwshqtb/metaobject/meta_object_t.h"
#include "hwshqtb/metaobject/register_object.h"
#include "hwshqtb/ui/im_host_t.h"
#include "hwshqtb/ui/world_t.h"
#include "hwshqtb/ui/push_button_t.h"
#include "hwshqtb/ui/widget_t.h"
#include "hwshqtb/ui/widget_world_t.h"
#include "step_dispatch_test.h"

using namespace hwshqtb::gui;
using hwshqtb::ui::im_host_t;
using hwshqtb::ui::world_t;
using hwshqtb::ui::push_button_t;
using hwshqtb::ui::widget_t;
using hwshqtb::ui::widget_world_t;

namespace item_input_state_test {

int g_checks = 0;
int g_failures = 0;

void check(bool ok, const char* what, int line) {
    ++g_checks;
    if (!ok) {
        std::printf("  [FAIL] %s (line %d)\n", what, line);
        ++g_failures;
    }
}

#define CHECK(...) check((__VA_ARGS__), #__VA_ARGS__, __LINE__)

/// One delivered event, in the old single-step field shape the assertions read.
struct recorded_t {
    point_t mouse{};
    mouse_button_t buttons{};
    mouse_button_enum button = mouse_button_enum::LEFT;
    bool mouse_pressed = false;
    bool mouse_released = false;
    std::uint32_t modifiers = 0;
    /// @brief Whether the receiver's rectangle contained the pointer (derived; hover is a widget state).
    bool hovered = false;
    /// @brief Whether the LEFT button was held (derived from buttons; there is no shorthand field).
    bool mouse_down = false;
};

/// A widget that records what it was told. It derives from widget_t without an OBJECT table (the
/// documented test-fixture way); the hover hook keeps the base repaint request.
class probe_widget_t final: public widget_t {
public:
    using widget_t::widget_t;

    void device_event(device_event_t* event) override {
        ++interactions;
        const pointer_t& pointer = event->pointer();
        last = recorded_t{};
        last.mouse = pointer.position;
        last.buttons = pointer.buttons;
        last.button = pointer.button;
        last.mouse_pressed = pointer.pressed;
        last.mouse_released = pointer.released;
        last.modifiers = pointer.modifiers;
        last.hovered = rect().contains(pointer.position);
        last.mouse_down = (pointer.buttons & mouse_button_flag::LEFT) != mouse_button_flag::NONE;
        if (consume) {
            event->accept();
        }
    }

    void input_event(input_event_t* event) override {
        ++interactions;
        (void)event; // this suite drives the pointer only
        if (consume) {
            event->accept();
        }
    }

    void hovered_event(::hwshqtb::ui::hovered_event_t* event) override {
        ++hover_changes;
        last_hovered = event->hovered();
        ::hwshqtb::ui::widget_t::hovered_event(event); // keep the default state write and repaint
    }

    /// @brief Whether the probe consumes what it receives.
    bool consume = false;
    /// @brief How many events (device and input) reached this widget.
    int interactions = 0;
    /// @brief The last event it received.
    recorded_t last{};
    /// @brief How many hovered_event() calls fired.
    int hover_changes = 0;
    /// @brief The argument of the last hovered_event() call.
    bool last_hovered = false;
    /// @brief How many hovered_changed() signal emissions this widget saw.
    int hover_signal_changes = 0;
};

/// A registered control (the object registry builds it by name) that records the pointer edges it
/// receives and consumes them. It is the probe for the session-end cases: a press that was swallowed
/// shows up as one press edge fewer.
class press_probe_t final: public widget_t {
    OBJECT

public:
    press_probe_t():
        widget_t(nullptr) {
        set_focus_policy(::hwshqtb::ui::focus_policy_enum::TAB_FOCUS); // a rebuilt object is focusable again
    }

    explicit press_probe_t(widget_t* parent):
        widget_t(parent) {
        set_focus_policy(::hwshqtb::ui::focus_policy_enum::TAB_FOCUS);
    }

    extent_t size_hint() const override {
        return _natural_size;
    }

    void device_event(device_event_t* event) override {
        ++device_steps;
        if (event->pointer().pressed) {
            ++presses;
        }
        if (event->pointer().released) {
            ++releases;
        }
        event->accept(); // a consumed press is what the host's delivery cursor follows
    }

    /// @brief How many device steps reached the control.
    int device_steps = 0;
    /// @brief How many press edges reached the control.
    int presses = 0;
    /// @brief How many release edges reached the control.
    int releases = 0;

private:
    /// @brief The fake content size the probe reports: one row tall enough for the test presses.
    extent_t _natural_size{ 120, 26 };
};
META_OBJECT(press_probe_t);
META_REGISTER_TYPE(press_probe_t);

/// The reflected type name of press_probe_t (also keeps its registration linked).
const std::string_view press_probe_type = press_probe_t::static_meta_object.class_name();

/// A widget world whose input landing point is observable: a call through a world_t& must reach this
/// override, so the base reference and the direct call name the same behaviour.
class counting_world_t final: public widget_world_t {
public:
    explicit counting_world_t(::hwshqtb::gui::window_t& window):
        widget_world_t(window) { }

    bool dispatch_input(const ::hwshqtb::gui::interaction_t& step) override {
        ++dispatch_calls;
        return widget_world_t::dispatch_input(step);
    }

    /// @brief How many steps arrived at the override, whichever reference named the object.
    int dispatch_calls = 0;
};

/// The reflected type name of push_button_t (naming it also keeps its translation unit linked, which
/// is what registers the type in a static build).
const std::string_view button_type = push_button_t::static_meta_object.class_name();

/// A pointer step at @p p with no edges (a move).
interaction_t move_to(point_t p) {
    interaction_t in;
    in.mouse = p;
    return in;
}

/// The press edge of the LEFT button at @p p, with the button still held.
interaction_t press_at(point_t p) {
    interaction_t in = move_to(p);
    in.buttons = mouse_button_flag::LEFT;
    in.button = mouse_button_enum::LEFT;
    in.mouse_pressed = true;
    return in;
}

/// The release edge of the LEFT button at @p p.
interaction_t release_at(point_t p) {
    interaction_t in = move_to(p);
    in.button = mouse_button_enum::LEFT;
    in.mouse_released = true;
    return in;
}

/// Paint @p widget into a fresh image and return one pixel of its content.
color_t paint_pixel(widget_t& widget, int x, int y) {
    const rect_t bounds = widget.rect();
    image_t device{ extent_t{ bounds.width(), bounds.height() } };
    painter_t painter{ device };
    painter.begin();
    paint_tree(widget, painter, region_t{ painter.clip_rect() });
    painter.end();
    return device.pixel(x, y);
}

/// @brief Pump the dispatcher until @p predicate holds.
/// @param predicate The condition to wait for.
/// @param rounds The round cap; the dispatcher pumps ONE system event per round.
/// @return Whether the predicate held within @p rounds rounds.
/// @note A few rounds are enough: the pushed event is behind at most the window's own lifecycle
///       events, and the dummy video driver produces only a handful.
template <typename Predicate>
bool pump_until(Predicate predicate, int rounds = 64) {
    for (int round = 0; round < rounds; ++round) {
        if (predicate()) {
            return true;
        }
        (void)hwshqtb::metaobject::event_dispatcher_t::instance().process_events();
    }
    return predicate();
}

/// @brief Let the dispatcher consume everything already queued.
/// @param rounds The number of pump rounds; one round takes ONE system event.
/// @note Used where waiting for a value would be ambiguous: two injected cases can expect the same
///       point, so "the state already holds it" proves nothing about the event just pushed. Pumping a
///       fixed number of rounds guarantees the event was consumed before the assertion reads it.
void pump_queued(int rounds = 32) {
    for (int round = 0; round < rounds; ++round) {
        (void)hwshqtb::metaobject::event_dispatcher_t::instance().process_events();
    }
}

/// @brief Assert that the pointer landed on @p expected, naming the injected case on failure.
/// @param what The case, e.g. "NaN y".
/// @param got The position the window's input state holds.
/// @param expected The point the saturation rule requires.
/// @param line The CHECK line to report.
void check_point(const char* what, point_t got, point_t expected, int line) {
    ++g_checks;
    if (!(got == expected)) {
        std::printf("  [FAIL] %s: (%d, %d) != (%d, %d) (line %d)\n", what, got.x(), got.y(),
            expected.x(), expected.y(), line);
        ++g_failures;
    }
}

#define CHECK_POINT(what, got, expected) check_point((what), (got), (expected), __LINE__)

}  // namespace item_input_state_test

using namespace item_input_state_test;  // the file-local test namespace stays the file's vocabulary

int main(int argc, char** argv) {
    std::printf("== Item input state (hover / delivery cursor) ==\n");

    // -----------------------------------------------------------------------
    // (1) Hover: the state write, the authority's event path, the no-change case.
    // -----------------------------------------------------------------------
    {
        probe_widget_t widget;
        widget.set_geometry(rect_t{ 0, 0, 100, 40 });
        widget.clear_damage(); // set_geometry() itself requests a repaint; start from a clean record
        widget.connect("hovered_changed(bool) const",
                       [&widget](bool) { ++widget.hover_signal_changes; });
        CHECK(!widget.hovered());
        CHECK(widget.damage().is_empty());

        // set_hovered() is the STATE write: state, signal, repaint. It does not dispatch the event
        // (the authority owns that direction and says WHEN the hover changed).
        widget.set_hovered(true);
        CHECK(widget.hovered());
        CHECK(!widget.damage().is_empty()); // the change requested a repaint
        CHECK(widget.hover_changes == 0);   // a state write raises no event
        CHECK(widget.hover_signal_changes == 1);

        widget.clear_damage();
        widget.set_hovered(true); // the same value again
        CHECK(widget.hovered());
        CHECK(widget.damage().is_empty()); // ... is NOT a change: no new damage
        CHECK(widget.hover_changes == 0);
        CHECK(widget.hover_signal_changes == 1);

        widget.set_hovered(false);
        CHECK(!widget.hovered());
        CHECK(!widget.damage().is_empty());
        CHECK(widget.hover_changes == 0);
        CHECK(widget.hover_signal_changes == 2);

        widget.clear_damage();
        widget.set_hovered(false); // already false
        CHECK(widget.damage().is_empty());
        CHECK(widget.hover_changes == 0);
        CHECK(widget.hover_signal_changes == 2);

        // The AUTHORITY's path: it dispatches a hovered_event_t, whose default handler writes the
        // state through set_hovered() and then runs the probe's own reaction.
        widget.clear_damage();
        ::hwshqtb::ui::hovered_event_t enter{ true };
        CHECK(widget.event(&enter));
        CHECK(widget.hovered());
        CHECK(!widget.damage().is_empty());
        CHECK(widget.hover_changes == 1);
        CHECK(widget.last_hovered);

        widget.clear_damage();
        ::hwshqtb::ui::hovered_event_t leave{ false };
        CHECK(widget.event(&leave));
        CHECK(!widget.hovered());
        CHECK(!widget.damage().is_empty());
        CHECK(widget.hover_changes == 2);
        CHECK(!widget.last_hovered);

        widget.clear_damage();
        CHECK(widget.event(&leave)); // the handler runs; no real change, so nothing else does
        CHECK(widget.damage().is_empty());
        CHECK(widget.hover_changes == 3);
    }

    // -----------------------------------------------------------------------
    // (2) The implicit grab: a press points the world's delivery cursor at the delivery target, the
    //     press/release edges arrive inside the step, a move far outside still reaches the target,
    //     and the release clears the cursor. No item state is written by any of it.
    // -----------------------------------------------------------------------
    {
        probe_widget_t& root = *new probe_widget_t;
        root.set_geometry(rect_t{ 0, 0, 200, 100 });
        probe_widget_t& target = *new probe_widget_t{ &root };
        target.set_geometry(rect_t{ 10, 10, 60, 30 });
        probe_widget_t& other = *new probe_widget_t{ &root };
        other.set_geometry(rect_t{ 110, 10, 60, 30 });
        world_t world;
        world.add_item(&root);
        CHECK(world.mouse_target() == nullptr);

        (void)world.dispatch_input(press_at(point_t{ 20, 20 })); // inside `target`
        CHECK(target.hovered());
        CHECK(world.mouse_target() == &target);
        // The edge is the step's own data: the item stores no press state of its own.
        CHECK(target.last.mouse_pressed);
        CHECK(target.last.mouse_down);
        CHECK(target.last.button == mouse_button_enum::LEFT);
        CHECK(!target.last.mouse_released);

        // Far away, outside every rectangle, with the button still held.
        const int target_interactions = target.interactions;
        const int other_interactions = other.interactions;
        (void)world.dispatch_input(move_to(point_t{ 400, 300 }));
        CHECK(target.interactions == target_interactions + 1); // the implicit grab delivers
        CHECK(other.interactions == other_interactions);
        CHECK(!target.hovered());                          // hover follows the pointer ...
        CHECK(world.mouse_target() == &target);           // ... delivery follows the cursor
        CHECK(!target.last.mouse_pressed);                 // this step carries no press edge

        // The release far away still reaches the target; then the cursor clears.
        (void)world.dispatch_input(release_at(point_t{ 400, 300 }));
        CHECK(target.interactions == target_interactions + 2);
        CHECK(target.last.mouse_released);
        CHECK(world.mouse_target() == nullptr);

        // A press on the other item now works: the cursor was given back.
        (void)world.dispatch_input(press_at(point_t{ 120, 20 }));
        CHECK(world.mouse_target() == &other);
        CHECK(other.last.mouse_pressed);
        (void)world.dispatch_input(release_at(point_t{ 120, 20 }));
        CHECK(world.mouse_target() == nullptr);
    }

    // -----------------------------------------------------------------------
    // (3) Hover migration: A -> B -> outside.
    // -----------------------------------------------------------------------
    {
        probe_widget_t& root = *new probe_widget_t;
        root.set_geometry(rect_t{ 0, 0, 200, 100 });
        probe_widget_t& a = *new probe_widget_t{ &root };
        a.set_geometry(rect_t{ 10, 10, 60, 30 });
        probe_widget_t& b = *new probe_widget_t{ &root };
        b.set_geometry(rect_t{ 110, 10, 60, 30 });
        world_t world;
        world.add_item(&root);

        (void)world.dispatch_input(move_to(point_t{ 20, 20 }));
        CHECK(a.hovered());
        CHECK(!b.hovered());
        CHECK(!root.hovered()); // only the hit item carries hover

        (void)world.dispatch_input(move_to(point_t{ 120, 20 }));
        CHECK(!a.hovered()); // the old target was cleared
        CHECK(b.hovered());
        CHECK(!root.hovered());

        // The hover change is reported by hovered_event_t: it is not a synthetic interaction step.
        CHECK(a.interactions > 0);
        CHECK(a.hover_changes == 2); // entered (true), then left (false)
        CHECK(!a.last_hovered);
        CHECK(!a.last.mouse_down && !a.last.mouse_pressed && !a.last.mouse_released);

        (void)world.dispatch_input(move_to(point_t{ 400, 300 })); // outside the tree
        CHECK(!b.hovered());
        CHECK(!root.hovered());
    }

    // -----------------------------------------------------------------------
    // (4) Disabled and not-visible items never enter hover.
    // -----------------------------------------------------------------------
    {
        probe_widget_t widget;
        widget.set_geometry(rect_t{ 0, 0, 100, 40 });
        widget.set_enabled(false);
        widget.set_hovered(true);
        CHECK(!widget.hovered()); // refused: a disabled item cannot be hovered
        CHECK(widget.hover_changes == 0);

        widget.set_enabled(true);
        widget.set_hovered(true);
        CHECK(widget.hovered());
        widget.set_hovered(false);

        widget.set_visible(false);
        widget.set_hovered(true);
        CHECK(!widget.hovered()); // hidden by its own flag

        probe_widget_t parent;
        parent.set_geometry(rect_t{ 0, 0, 100, 40 });
        probe_widget_t child{ &parent };
        child.set_geometry(rect_t{ 10, 10, 30, 20 });
        parent.set_visible(false);
        child.set_hovered(true);
        CHECK(!child.hovered()); // hidden by an ANCESTOR: not visible in the window
    }
    {
        probe_widget_t& root = *new probe_widget_t;
        root.set_geometry(rect_t{ 0, 0, 200, 100 });
        probe_widget_t& hidden = *new probe_widget_t{ &root };
        hidden.set_geometry(rect_t{ 10, 10, 60, 30 });
        hidden.set_visible(false);
        probe_widget_t& disabled = *new probe_widget_t{ &root };
        disabled.set_geometry(rect_t{ 110, 10, 60, 30 });
        disabled.set_enabled(false);
        world_t world;
        world.add_item(&root);

        (void)world.dispatch_input(move_to(point_t{ 20, 20 })); // over the hidden item
        CHECK(!hidden.hovered());
        CHECK(root.hovered()); // the visible ancestor is the target

        (void)world.dispatch_input(move_to(point_t{ 120, 20 })); // over the disabled item
        CHECK(!disabled.hovered());
        CHECK(root.hovered());

        // A press over a disabled item is not delivered to it either: the hit test never reaches it,
        // so the root (the item that contains the point) is the delivery target.
        (void)world.dispatch_input(press_at(point_t{ 120, 20 }));
        CHECK(world.mouse_target() == &root);
        (void)world.dispatch_input(release_at(point_t{ 120, 20 }));
        CHECK(world.mouse_target() == nullptr);
    }

    // -----------------------------------------------------------------------
    // (5) A control derives its OWN down appearance from the step it consumed: the framework keeps
    //     no press state, so push_button_t paints the down look only while its consumed press is held.
    // -----------------------------------------------------------------------
    {
        push_button_t& button = *new push_button_t;
        button.set_geometry(rect_t{ 0, 0, 100, 30 });
        world_t world;
        world.add_item(&button); // the button is the tree root: the world drives it directly
        const color_t normal = paint_pixel(button, 2, 2);

        (void)world.dispatch_input(move_to(point_t{ 20, 15 }));
        CHECK(button.hovered());
        const color_t hovered = paint_pixel(button, 2, 2);
        CHECK(!(normal == hovered)); // the hover colour came from hovered()

        (void)world.dispatch_input(press_at(point_t{ 20, 15 }));
        const color_t down = paint_pixel(button, 2, 2);
        CHECK(!(down == hovered)); // the down colour came from the control's own consumed press

        (void)world.dispatch_input(release_at(point_t{ 20, 15 }));
        CHECK((paint_pixel(button, 2, 2) == hovered)); // the release cleared the down look

        (void)world.dispatch_input(move_to(point_t{ 200, 200 })); // outside the tree
        CHECK(!button.hovered());
        CHECK((paint_pixel(button, 2, 2) == normal));
    }

    // -----------------------------------------------------------------------
    // (6) The immediate host mirrors its inner hover into the control's widget state, and owns the
    //     pointer delivery cursor itself: a consumed press takes it, the release gives it back.
    // -----------------------------------------------------------------------
    {
        image_t image{ 240, 160 };
        painter_t painter{ image };
        painter.begin();
        im_host_t host;
        host.set_geometry(rect_t{ 0, 0, 240, 160 });
        host.set_frame_handler([](im_host_t& driven) {
            (void)driven.control(button_type, "ok");
        });
        paint_tree(host, painter, region_t{ painter.clip_rect() });
        auto* const button = static_cast<push_button_t*>(host.widget(button_type, "ok"));
        CHECK(button != nullptr);
        CHECK(host.captured_control() == nullptr);

        // Park the pointer away from the control: the idle look is the not-hovered one.
        dispatch_step(host, move_to(point_t{ 500, 500 }));
        paint_tree(host, painter, region_t{ painter.clip_rect() });
        CHECK(!button->hovered());
        const color_t idle = paint_pixel(*button, 2, 2);

        // Hover pass: the host mirrors the hover it computed into the control's widget state.
        dispatch_step(host, move_to(point_t{ 10, 13 }));
        paint_tree(host, painter, region_t{ painter.clip_rect() });
        CHECK(button->hovered());
        const color_t hovered = paint_pixel(*button, 2, 2);
        CHECK(!(idle == hovered));

        // A press pass: the host consumed the press, points its delivery cursor at the button, and the
        // button paints its own down look.
        dispatch_step(host, press_at(point_t{ 10, 13 }));
        paint_tree(host, painter, region_t{ painter.clip_rect() });
        CHECK(button->hovered());
        CHECK(host.captured_control() == button);
        const color_t down = paint_pixel(*button, 2, 2);
        CHECK(!(down == hovered));
        CHECK(!button->get_clicked()); // pressing is not clicking

        // Dragging out keeps the cursor and the down look, but not the hover.
        dispatch_step(host, move_to(point_t{ 500, 500 }));
        paint_tree(host, painter, region_t{ painter.clip_rect() });
        CHECK(!button->hovered());
        CHECK(host.captured_control() == button);
        CHECK((paint_pixel(*button, 2, 2) == down)); // the down look survives the hover loss

        // The release arrives outside: the cursor clears and the control clears its down look.
        dispatch_step(host, release_at(point_t{ 500, 500 }));
        paint_tree(host, painter, region_t{ painter.clip_rect() });
        CHECK(host.captured_control() == nullptr);
        CHECK(!button->hovered());
        CHECK(!button->get_clicked()); // released outside: no click
        CHECK((paint_pixel(*button, 2, 2) == idle));

        // A full press-release inside clicks exactly once, and the cursor and down look follow it.
        dispatch_step(host, press_at(point_t{ 10, 13 }));
        paint_tree(host, painter, region_t{ painter.clip_rect() });
        CHECK(host.captured_control() == button);
        CHECK(!button->get_clicked());
        dispatch_step(host, release_at(point_t{ 10, 13 }));
        paint_tree(host, painter, region_t{ painter.clip_rect() });
        CHECK(host.captured_control() == nullptr);
        CHECK(button->get_clicked());
        painter.end();
    }

    // -----------------------------------------------------------------------
    // (6b) ENDING THE SESSION GIVES THE INNER CURSOR BACK. A press inside the host points the host's
    //      delivery cursor at the control; when the window adapter ends the session (the pointer left
    //      the client area, or the window lost the focus), the world delivers ONE synthetic release
    //      through the normal path, so the control clears its pressed look and the host forgets the
    //      capture. The next press must then be delivered again.
    //
    //      Counter-proof: without the session end the grab is unchanged — a second press while the
    //      first is still held is NOT delivered, and only the release gives the cursor back.
    // -----------------------------------------------------------------------
    {
        image_t image{ 240, 160 };
        painter_t painter{ image };
        painter.begin();
        ::hwshqtb::gui::offscreen_window_t window{ extent_t{ 240, 160 } };
        widget_world_t window_world{ window };
        auto* const root = new widget_t;
        auto* const host = new im_host_t;
        host->set_parent(root);
        host->set_geometry(rect_t{ 0, 0, 240, 160 });
        host->set_frame_handler([](im_host_t& driven) {
            (void)driven.control(press_probe_type, "probe");
        });
        window_world.set_root_widget(root);
        const region_t full{ rect_t{ 0, 0, 240, 160 } };
        paint_tree(*root, painter, full);
        auto* const probe = static_cast<press_probe_t*>(host->widget(press_probe_type, "probe"));
        CHECK(probe != nullptr);
        CHECK(host->captured_control() == nullptr);

        // Positive: press -> pointer leaves -> the session-end hook clears the inner capture.
        (void)window_world.dispatch_input(press_at(point_t{ 10, 13 }));
        paint_tree(*root, painter, full);
        CHECK(host->captured_control() == probe);
        CHECK(probe->presses == 1);
        CHECK(probe->releases == 0);

        // The pointer left the client area: the window dispatches a leave_event_t, the world (the ONE
        // owner of this state) clears it in its handler, and repaints the damage the clearing recorded.
        ::hwshqtb::gui::leave_event_t leave_notice;
        (void)::hwshqtb::metaobject::core_application::send_event(&window_world, &leave_notice);
        paint_tree(*root, painter, full);
        CHECK(host->captured_control() == nullptr); // the synthetic release gave the cursor back
        CHECK(probe->releases == 1);                // ... and cleared the pressed look
        CHECK(probe->presses == 1);                 // ... without faking another press

        // Positive: back inside the host, the NEXT press is delivered (was swallowed before the fix).
        (void)window_world.dispatch_input(move_to(point_t{ 50, 20 }));
        paint_tree(*root, painter, full);
        (void)window_world.dispatch_input(press_at(point_t{ 20, 20 }));
        paint_tree(*root, painter, full);
        CHECK(probe->presses == 2);
        CHECK(host->captured_control() == probe);
        (void)window_world.dispatch_input(release_at(point_t{ 20, 20 }));
        paint_tree(*root, painter, full);
        CHECK(probe->releases == 2);
        CHECK(host->captured_control() == nullptr);

        // Negative: without a session end the behaviour is unchanged: the held press keeps the grab,
        // so another press is not delivered; the release then gives the cursor back and a fresh press
        // works again.
        (void)window_world.dispatch_input(press_at(point_t{ 10, 13 }));
        paint_tree(*root, painter, full);
        CHECK(probe->presses == 3);
        CHECK(host->captured_control() == probe);
        (void)window_world.dispatch_input(press_at(point_t{ 30, 20 }));
        paint_tree(*root, painter, full);
        CHECK(probe->presses == 3); // the grab suppresses a second press
        CHECK(host->captured_control() == probe);
        (void)window_world.dispatch_input(release_at(point_t{ 30, 20 }));
        paint_tree(*root, painter, full);
        CHECK(probe->releases == 3);
        CHECK(host->captured_control() == nullptr);
        (void)window_world.dispatch_input(press_at(point_t{ 10, 13 }));
        paint_tree(*root, painter, full);
        CHECK(probe->presses == 4);
        painter.end();
    }

    // -----------------------------------------------------------------------
    // (6c) dispatch_input() is ONE virtual landing point: a call through a world_t& reaches the
    //      widget world's override exactly like a direct call, so a caller that names the object by
    //      its base type does not silently lose the frame request the override adds.
    // -----------------------------------------------------------------------
    {
        ::hwshqtb::gui::offscreen_window_t window{ extent_t{ 240, 160 } };
        counting_world_t window_world{ window };
        auto* const root = new widget_t;
        root->set_geometry(rect_t{ 0, 0, 240, 160 });
        window_world.set_root_widget(root);

        world_t& as_world = window_world;
        interaction_t move;
        move.mouse = point_t{ 5, 5 };
        CHECK(!as_world.dispatch_input(move)); // the plain root widget consumes nothing
        CHECK(window_world.dispatch_calls == 1); // ... but the base reference ran the override
        CHECK(!window_world.dispatch_input(move));
        CHECK(window_world.dispatch_calls == 2);
    }

    // -----------------------------------------------------------------------
    // (7) The window adapter clears the hover when the mouse leaves the window.
    // -----------------------------------------------------------------------
    {
        (void)SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy");
        hwshqtb::metaobject::core_application application{ argc, argv };
        {
            gui_application_t gui;
            CHECK(gui_application_t::is_video_initialized());

            widget_world_t window{ "item_input_state", extent_t{ 200, 100 } };
            auto* const root = new probe_widget_t{};
            window.set_root_widget(root);
            window.window().repaint();
            CHECK(!root->hovered());

            // A motion through the real native filter chain makes the root the hover target.
            SDL_Event motion{};
            motion.type = SDL_EVENT_MOUSE_MOTION;
            motion.motion.windowID = window.window().window_id();
            motion.motion.x = 50.0f;
            motion.motion.y = 50.0f;
            CHECK(SDL_PushEvent(&motion));
            CHECK(pump_until([root] {
                return root->hovered();
            }));

            // The pointer left the client area: the world (the ONE owner of this state) clears it,
            // and the window repaints the damage the clearing recorded.
            SDL_Event leave{};
            leave.type = SDL_EVENT_WINDOW_MOUSE_LEAVE;
            leave.window.windowID = window.window().window_id();
            CHECK(SDL_PushEvent(&leave));
            CHECK(pump_until([root] {
                return !root->hovered();
            }));

            // Focus loss is the other end of the same session: it clears the state too.
            CHECK(SDL_PushEvent(&motion));
            CHECK(pump_until([root] {
                return root->hovered();
            }));
            SDL_Event focus_lost{};
            focus_lost.type = SDL_EVENT_WINDOW_FOCUS_LOST;
            focus_lost.window.windowID = window.window().window_id();
            CHECK(SDL_PushEvent(&focus_lost));
            CHECK(pump_until([root] {
                return !root->hovered();
            }));

            // -----------------------------------------------------------------------
            // (8) A pointer coordinate that is NaN, infinite or far outside the int range must not
            //      be converted to an int: that conversion is undefined behaviour in C++, so before
            //      the guard it could crash or miscompile the comparison it feeds. The saturation
            //      rule the window applies is pinned here, case by case, through the real native
            //      filter (SDL event -> window_t -> input_state_t).
            //
            //      Each case has ONE required answer. NaN -> the origin per axis, because a NaN
            //      carries no position and the origin is the only legal client-area point that needs
            //      no sign; NaN on one axis leaves the other axis alone. +inf and 1e30 saturate to
            //      INT_MAX, -inf and -1e30 to INT_MIN: an infinite coordinate still points somewhere,
            //      so it keeps its direction. The last case is the regression guard: a legitimate
            //      coordinate must land on exactly the pixel it landed on before the guard existed.
            // -----------------------------------------------------------------------
            {
                constexpr float inf = std::numeric_limits<float>::infinity();
                constexpr float nan = std::numeric_limits<float>::quiet_NaN();
                constexpr int int_max = std::numeric_limits<int>::max();
                constexpr int int_min = std::numeric_limits<int>::min();

                struct pointer_case_t {
                    const char* what;
                    float x;
                    float y;
                    point_t expected;
                };
                const pointer_case_t cases[] = {
                    { "NaN x, NaN y", nan, nan, point_t{ 0, 0 } },
                    { "NaN x", nan, 60.0f, point_t{ 0, 60 } },
                    { "NaN y", 30.0f, nan, point_t{ 30, 0 } },
                    { "+inf x", inf, 60.0f, point_t{ int_max, 60 } },
                    { "-inf x", -inf, 60.0f, point_t{ int_min, 60 } },
                    { "+1e30 x", 1e30f, 60.0f, point_t{ int_max, 60 } },
                    { "-1e30 y", 30.0f, -1e30f, point_t{ 30, int_min } },
                    // The regression: unchanged result for a value that always was in range
                    // (truncation towards zero is part of the contract, not a rounding choice).
                    { "100.75 x, 60.75 y", 100.75f, 60.75f, point_t{ 100, 60 } },
                };

                for (const pointer_case_t& c : cases) {
                    SDL_Event motion{};
                    motion.type = SDL_EVENT_MOUSE_MOTION;
                    motion.motion.windowID = window.window().window_id();
                    motion.motion.x = c.x;
                    motion.motion.y = c.y;
                    CHECK(SDL_PushEvent(&motion));
                    pump_queued();
                    // The EXACT point is required, not a range: a range wide enough to be honest
                    // would also accept the arbitrary value an unguarded conversion produces, which
                    // is exactly what this section has to rule out.
                    const point_t got = window.window().input_state().mouse_position();
                    CHECK_POINT(c.what, got, c.expected);
                }

                // The same value pushed twice must not drift: the guard is a pure function of the
                // coordinate, so a second NaN event reproduces the origin.
                SDL_Event repeat{};
                repeat.type = SDL_EVENT_MOUSE_MOTION;
                repeat.motion.windowID = window.window().window_id();
                repeat.motion.x = nan;
                repeat.motion.y = nan;
                CHECK(SDL_PushEvent(&repeat));
                pump_queued();
                CHECK_POINT("NaN repeated", window.window().input_state().mouse_position(), point_t(0, 0));
            }

            // ---- (9) platform text input follows the keyboard focus ----
            // SDL produces no SDL_EVENT_TEXT_INPUT unless text input is active for the focused window,
            // and it is off by default. The dummy driver generates no focus events, so this injects the
            // two the platform would produce, pumps one round and reads the state back through
            // SDL_TextInputActive. The injected events are the platform's OWN protocol, not a shortcut
            // around it: with the SDL_StartTextInput() call on FOCUS_GAINED removed, (9.1) fails.
            SDL_Window* const sdl_window = SDL_GetWindowFromID(window.window().window_id());
            CHECK(sdl_window != nullptr);
            CHECK(!SDL_TextInputActive(sdl_window)); // nothing enabled text input before the focus

            // (9.1) focus gained -> text input active.
            SDL_Event focus_gained{};
            focus_gained.type = SDL_EVENT_WINDOW_FOCUS_GAINED;
            focus_gained.window.windowID = window.window().window_id();
            CHECK(SDL_PushEvent(&focus_gained));
            CHECK(pump_until([sdl_window] {
                return SDL_TextInputActive(sdl_window);
            }));
            CHECK(SDL_TextInputActive(sdl_window));

            // (9.2) focus lost -> text input inactive again.
            SDL_Event text_focus_lost{};
            text_focus_lost.type = SDL_EVENT_WINDOW_FOCUS_LOST;
            text_focus_lost.window.windowID = window.window().window_id();
            CHECK(SDL_PushEvent(&text_focus_lost));
            CHECK(pump_until([sdl_window] {
                return !SDL_TextInputActive(sdl_window);
            }));
            CHECK(!SDL_TextInputActive(sdl_window));

            // (9.3) show() starts it when the window already owns the focus (the dummy driver grants
            // the focus inside SDL_ShowWindow, i.e. before the queued FOCUS_GAINED is pumped), and
            // hide() stops it even though the window may still be the recorded focus.
            window.window().show();
            CHECK(SDL_TextInputActive(sdl_window));
            window.window().hide();
            CHECK(!SDL_TextInputActive(sdl_window));

            // (9.4) close() stops it too. close() quits the application, which is a no-op without a
            // running loop; the window is still alive, so the state can be read back.
            CHECK(SDL_PushEvent(&focus_gained));
            CHECK(pump_until([sdl_window] {
                return SDL_TextInputActive(sdl_window);
            }));
            window.window().close();
            CHECK(!SDL_TextInputActive(sdl_window));
        }
    }

    if (g_failures == 0) {
        std::printf("item input state: all %d checks passed\n", g_checks);
        return 0;
    }
    std::printf("item input state: %d checks, %d failure(s)\n", g_checks, g_failures);
    return 1;
}
