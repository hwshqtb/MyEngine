// W3: ui::world_t — a world IS its tree's input session (the interaction_t contract, applied to
// items rather than widgets only).
//
// The acceptance cases as executable checks:
//  1. hit + bubble: root > panel > button, point inside the button -> button, then (it returns false)
//     panel with the point translated into PANEL coordinates, then root; the first true stops;
//  2. a point inside the panel but outside the button -> only the panel (and up);
//  3. reverse order: two overlapping children -> the later child is hit (and the deepest widget wins);
//  4. invisible/disabled widgets and their subtrees are skipped by the hit test;
//  5. implicit grab: a press TAKES the pointer (independent of consumption); move far outside and
//     release -> BOTH move and release reach the item, which stays mouse_target() until the release;
//  6. focus: Tab cycles depth-first through the focusable widgets only (invisible/disabled/no_focus
//     skipped), wraps; Shift+Tab goes backwards; focus_in/focus_out fire exactly once per change;
//     focused() agrees; a focus that stopped being focusable is dropped IMMEDIATELY by the setter;
//  7. keys: with no focus a key interaction is delivered to nobody; with focus exactly one widget
//     gets it (no bubbling);
//  8. item targets: a NON-widget item is hit, consumes, grabs, and is a focus station itself (the
//     im_host_t case), while the widget chain underneath sees nothing;
//  9. the two focus APIs: item_t::set_focused() asks the nearest world, world_t::set_focus() is the
//     management side; no world is a documented no-op, and the default single-focus policy moves the
//     old focus out before the new one in;
// 10. click focus: a PRESS (edge, not a move/release) focuses the hit item's nearest
//     CLICK_FOCUS/STRONG_FOCUS ancestor that is focusable; the focus is set BEFORE the item's own
//     device_event(), consumes nothing, is idempotent, and a press on a TAB_FOCUS/NO_FOCUS/disabled
//     item or on blank space leaves the current focus untouched;
// 11. a 2D top-level item's geometry is its rectangle in the world: painting, hit testing and pointer
//     routing all use the same origin, and a point outside it is painted nothing and routed nowhere.
//
// Plus the session's own choices: the hover report when the hover target changes, the one delivery
// cursor a press takes (and the release gives back), that the cursor wins over the hit test, and
// guarded pointers that turn null when a focused/delivered-to widget is deleted.
//
// No window and no video subsystem: a world with no window is a plain object, so this is headless
// like the other ui tests. The window adapter (widget_world_t) is exercised by examples/ui_demo.

#include <cstddef>
#include <cstdio>
#include <type_traits>
#include <vector>

#include "hwshqtb/gui/geometry.h"
#include "hwshqtb/gui/image_t.h"
#include "hwshqtb/gui/interaction_t.h"
#include "hwshqtb/gui/offscreen_window_t.h"
#include "hwshqtb/gui/painter_t.h"
#include "hwshqtb/metaobject/event_dispatcher_t.h"
#include "hwshqtb/metaobject/meta_method_t.h"
#include "hwshqtb/metaobject/meta_object_t.h"
#include "hwshqtb/metaobject/object_pointer_t.h"
#include "hwshqtb/ui/widget_t.h"
#include "hwshqtb/ui/world_t.h"
#include "hwshqtb/ui/world_view_t.h"

using namespace hwshqtb::gui;
using hwshqtb::ui::focus_policy_enum;
using hwshqtb::ui::item2d_t;
using hwshqtb::ui::item_t;
using hwshqtb::ui::widget_t;
using hwshqtb::ui::world_t;
using hwshqtb::ui::world_view_t;

/// The whole step-3 contract at compile time: the world is the CONTAINER of the top-level items, so
/// it must not be an item itself (no item geometry, no item parent, no item hooks).
static_assert(!std::is_base_of_v<item_t, world_t>,
    "world_t must not derive from item_t: the host is a plain object container");

/// @brief Whether @p T exposes the three item hooks publicly: naming a protected member from outside
///        the class is a substitution failure, so the answer is false exactly when they stay
///        protected internal hooks.
template <typename T, typename = void>
struct hooks_are_public_trait: std::false_type { };

template <typename T>
struct hooks_are_public_trait<T,
    std::void_t<decltype(&T::paint_event), decltype(&T::device_event), decltype(&T::input_event)>>
    : std::true_type { };

// A view is an item like any other: its hooks are the internal tree landings, so external code can
// only reach the view through the public item entries (event() / device() / input()).
static_assert(!hooks_are_public_trait<world_view_t>::value,
    "world_view_t's event hooks must stay protected");

namespace world_session_test {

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

/// One delivery, in the shape the session's two events describe: the old single-step fields are
/// rebuilt here so the assertions can read the payload the way the old interaction_t was read.
struct recorded_t {
    point_t mouse{};
    mouse_button_t buttons{};
    bool mouse_pressed = false;
    bool mouse_released = false;
    mouse_button_enum button = mouse_button_enum::LEFT;
    point_t wheel{};
    std::string text_input{};
    std::uint32_t modifiers = 0;
    int key = 0;
    bool key_pressed = false;
    bool key_released = false;
    /// @brief Whether the receiver's rectangle contained the pointer of this step (derived here).
    bool hovered = false;
    /// @brief Whether the LEFT button was held for this step (derived from buttons here).
    bool mouse_down = false;
};

/// One delivery: which widget saw which event, and the payload it saw.
struct delivery_t {
    const void* widget = nullptr;
    /// @brief The delivered payload; only the fields of its event class are set.
    recorded_t in{};
    /// @brief Which event arrived: true for device_event_t, false for input_event_t.
    bool device = true;
};

/// The global delivery log (in call order), so the tests can assert order AND payload.
std::vector<delivery_t>& log() {
    static std::vector<delivery_t> entries;
    return entries;
}

void clear_log() {
    log().clear();
}

/// A widget that records every delivered event and returns a configurable result. It also counts the
/// focus hooks, which is how "exactly once per change" is checked. A test fixture, not a reflected
/// class: it derives from widget_t without an OBJECT table (the documented way, as in ui_test.cpp).
class probe_widget_t final: public widget_t {
public:
    using widget_t::widget_t;

    void device_event(::hwshqtb::gui::device_event_t* event) override {
        const ::hwshqtb::gui::pointer_t& pointer = event->pointer();
        delivery_t delivery;
        delivery.widget = this;
        delivery.device = true;
        delivery.in.mouse = pointer.position;
        delivery.in.buttons = pointer.buttons;
        delivery.in.button = pointer.button;
        delivery.in.mouse_pressed = pointer.pressed;
        delivery.in.mouse_released = pointer.released;
        delivery.in.modifiers = pointer.modifiers;
        delivery.in.hovered = rect().contains(pointer.position);
        delivery.in.mouse_down =
            (pointer.buttons & ::hwshqtb::gui::mouse_button_flag::LEFT)
            != ::hwshqtb::gui::mouse_button_flag::NONE;
        log().push_back(delivery);
        ++mouse_steps;
        if (pointer.pressed) {
            ++presses;
            press_focused = focused(); // the session must focus before the delivery
        }
        if (pointer.released) {
            ++releases;
        }
        if (delivery.in.hovered) {
            ++hovered_steps;
        }
        else {
            ++unhovered_steps;
        }
        if (consume) {
            event->accept();
        }
    }

    void input_event(::hwshqtb::gui::input_event_t* event) override {
        const ::hwshqtb::gui::input_t& in = event->input();
        delivery_t delivery;
        delivery.widget = this;
        delivery.device = false;
        delivery.in.key = in.key;
        delivery.in.key_pressed = in.key_pressed;
        delivery.in.key_released = in.key_released;
        delivery.in.text_input = in.text_input;
        delivery.in.wheel = in.wheel;
        delivery.in.modifiers = in.modifiers;
        log().push_back(delivery);
        if (in.key != 0) {
            ++key_steps;
            last_key = in.key;
        }
        if (consume) {
            event->accept();
        }
    }

    void hovered_event(::hwshqtb::ui::hovered_event_t* event) override {
        ++hover_events;
        last_hovered = event->hovered();
        widget_t::hovered_event(event); // keep the visual state write and its repaint request
    }

    void focused_event(::hwshqtb::ui::focused_event_t* event) override {
        if (event->has_focus()) {
            ++focus_ins;
        }
        else {
            ++focus_outs;
        }
        widget_t::focused_event(event); // keep the visual focus copy and its repaint request
    }

    void reset_counters() {
        mouse_steps = 0;
        presses = 0;
        releases = 0;
        hovered_steps = 0;
        unhovered_steps = 0;
        key_steps = 0;
        last_key = 0;
    }

    /// @brief Whether the widget consumed everything it was given.
    bool consume = false;
    /// @brief How many device events reached this widget.
    int mouse_steps = 0;
    /// @brief How many press edges reached this widget.
    int presses = 0;
    /// @brief How many release edges reached this widget.
    int releases = 0;
    /// @brief How many device deliveries had the pointer inside the widget.
    int hovered_steps = 0;
    /// @brief How many device deliveries had the pointer outside the widget.
    int unhovered_steps = 0;
    /// @brief How many input events carried a key.
    int key_steps = 0;
    /// @brief The last key code delivered (0 when none).
    int last_key = 0;
    /// @brief How many hovered_event() calls fired (the session's hover reports).
    int hover_events = 0;
    /// @brief The argument of the last hovered_event().
    bool last_hovered = false;
    /// @brief How many focus_in_event() calls fired.
    int focus_ins = 0;
    /// @brief How many focus_out_event() calls fired.
    int focus_outs = 0;
    /// @brief Whether the last press it received arrived while it already held the focus.
    bool press_focused = false;
};

/// The three-level tree of acceptance 1/2, owned by the world. Global geometry: root (0,0)-(400,300),
/// panel (10,20)-(210,170), button (40,60)-(100,90).
struct scene_t {
    world_t world;
    probe_widget_t& root = *new probe_widget_t;
    probe_widget_t& panel = *new probe_widget_t{ &root };
    probe_widget_t& button = *new probe_widget_t{ &panel };

    scene_t() {
        root.set_geometry(rect_t{ 0, 0, 400, 300 });
        panel.set_geometry(rect_t{ 10, 20, 200, 150 });
        button.set_geometry(rect_t{ 30, 40, 60, 30 });
        world.add_item(&root);
    }
};

/// A plain mouse snapshot at @p p (global coordinates; nothing held, no edges).
interaction_t move_to(point_t p) {
    interaction_t in;
    in.mouse = p;
    return in;
}

/// The press edge at @p p (global coordinates), with the button still held.
interaction_t press_at(point_t p) {
    interaction_t in = move_to(p);
    in.buttons = mouse_button_flag::LEFT;
    in.mouse_pressed = true;
    return in;
}

/// The release edge at @p p (global coordinates).
interaction_t release_at(point_t p) {
    interaction_t in = move_to(p);
    in.mouse_released = true;
    return in;
}

/// A NON-widget item: the ui::im_host_t role in its minimal form. It consumes everything it is
/// delivered, so the widget chain underneath must never see it. A test fixture, not a reflected
/// class (like probe_widget_t, it inherits the meta-object of its base).
class item_probe_t final: public item2d_t {
public:
    item_probe_t(widget_t* parent, rect_t geometry) {
        set_parent(parent);
        set_geometry(geometry);
    }

    extent_t size_hint() const override {
        return extent_t{};
    }

    extent_t minimum_size_hint() const override {
        return extent_t{};
    }

    item2d_t* hit(const ray_t& ray) const override {
        return rect().contains(ray.pixel_origin()) ? const_cast<item_probe_t*>(this) : nullptr;
    }

    void device_event(::hwshqtb::gui::device_event_t* event) override {
        ++steps;
        event->accept();
    }

    void input_event(::hwshqtb::gui::input_event_t* event) override {
        ++steps;
        event->accept();
    }

    void focused_event(::hwshqtb::ui::focused_event_t* event) override {
        // A non-widget focus station stores no flag; it only reacts to the authority's event.
        ++focus_events;
        last_has_focus = event->has_focus();
    }

    /// @brief How many interactions reached this item.
    int steps = 0;
    /// @brief How many focused_event() notifications reached this item (the authority's reports).
    int focus_events = 0;
    /// @brief The argument of the last focused_event() notification.
    bool last_has_focus = false;
};

/// A NON-2D item: the plain item_t leaf a world's top-level list can hold even though canvas traversal
/// (painting, hit testing) ignores it. A test fixture, not a reflected class.
class plain_probe_t final: public item_t {
};

/// A 2D item that records every paint pass it receives: the top-level list order is the paint order and
/// the world forwards the pass to the item itself. Its hit() claims its own rectangle, so the same
/// fixture checks the reverse hit priority. A test fixture, not a reflected class.
class ordered_probe_t final: public item2d_t {
public:
    /// @brief Place the item at @p geometry.
    /// @param geometry The item's rectangle in this world's coordinates: the same rectangle is painted,
    ///        hit-tested and mapped from.
    explicit ordered_probe_t(rect_t geometry) {
        set_geometry(geometry);
    }

    /// @brief The items that painted since the log was last cleared, in paint order.
    static std::vector<const ordered_probe_t*>& painted() {
        static std::vector<const ordered_probe_t*> entries;
        return entries;
    }

    item2d_t* hit(const ray_t& ray) const override {
        return rect().contains(ray.pixel_origin()) ? const_cast<ordered_probe_t*>(this) : nullptr;
    }

    void device_event(::hwshqtb::gui::device_event_t* event) override {
        ++device_steps;
        if (consume) {
            event->accept();
        }
    }

    void paint_event(::hwshqtb::ui::paint_event_t* event) override {
        (void)event;
        painted().push_back(this);
    }

    /// @brief Whether a delivered device event is consumed.
    bool consume = false;
    /// @brief How many device events reached this item.
    int device_steps = 0;
};

/// A widget that records its paint passes and the steps delivered to it, and fills its rectangle so a
/// view's clip is observable in pixels. The fixture of the nested-world section: one widget is both
/// the presented world's content and the delivery probe. A test fixture, not a reflected class.
class nested_widget_t final: public widget_t {
public:
    using widget_t::widget_t;

    /// @brief The colour the widget fills its rectangle with.
    static constexpr color_t fill_color{ 30, 160, 90 };

    void device_event(::hwshqtb::gui::device_event_t* event) override {
        ++device_steps;
        last_position = event->pointer().position;
        if (event->pointer().pressed) {
            ++press_edges;
        }
        if (event->pointer().released) {
            ++release_edges;
        }
        if (consume) {
            event->accept();
        }
    }

    void input_event(::hwshqtb::gui::input_event_t* event) override {
        ++input_steps;
        last_key = event->input().key;
        if (consume) {
            event->accept();
        }
    }

    /// @brief How many paint passes reached this widget.
    int paints = 0;
    /// @brief How many device steps reached this widget.
    int device_steps = 0;
    /// @brief How many press edges reached this widget.
    int press_edges = 0;
    /// @brief How many release edges reached this widget.
    int release_edges = 0;
    /// @brief How many plane-less input steps reached this widget.
    int input_steps = 0;
    /// @brief The key code of the last plane-less step (0 when none).
    int last_key = 0;
    /// @brief The position of the last device step, in this widget's coordinates.
    point_t last_position{};
    /// @brief Whether a delivered step is consumed.
    bool consume = false;

protected:
    void paint_event(paint_event_t* event) override {
        ++paints;
        event->painter().set_color(fill_color);
        event->painter().fill_rect(rect());
    }
};

/// A world whose scroll landing point is observable: event() must dispatch the request to
/// scroll_event(), which drops it because this world has no window (the offscreen contract).
class scroll_probe_world_t final: public world_t {
public:
    /// @brief How many scroll requests reached the handler.
    int scroll_events = 0;

protected:
    void scroll_event(::hwshqtb::ui::scroll_event_t* event) override {
        ++scroll_events;
        world_t::scroll_event(event);
    }
};

/// A Tab snapshot; @p shift selects Shift+Tab.
interaction_t tab(bool shift) {
    interaction_t in;
    in.key = interaction_t::tab_key;
    in.key_pressed = true;
    in.modifiers = shift ? modifier_bits(modifier_flag::SHIFT) : 0u;
    return in;
}

/// @brief The world @p item's parent chain names: a world parent is it, an item parent keeps the
///        walk going, any other parent names none.
/// @return The world the chain names, or nullptr.
/// @note The reference the stored item_t::world() pointer must always agree with; the world-pointer
///       section compares the two so a stamp that misses a subtree cannot hide behind the pointer.
world_t* world_named_by_chain(const item_t& item) {
    for (const ::hwshqtb::metaobject::object_t* current = item.parent(); current != nullptr;
         current = current->parent()) {
        if (const auto* const world = dynamic_cast<const world_t*>(current)) {
            return const_cast<world_t*>(world);
        }
        if (!current->is_item()) {
            return nullptr;
        }
    }
    return nullptr;
}

}  // namespace world_session_test

using namespace world_session_test;  // the file-local test namespace stays the file's own vocabulary

int main() {
    std::printf("== W3: ui::world_t (the tree's input session) ==\n");

    // ---- (0) the interaction_t shape: keys and the mouse defaults ----
    {
        static_assert(std::is_aggregate_v<interaction_t>);
        CHECK(interaction_t::tab_key == 9);

        interaction_t fresh;
        CHECK(fresh.key == 0);
        CHECK(!fresh.key_pressed);
        CHECK(!fresh.key_released);
        CHECK((fresh.buttons & mouse_button_flag::LEFT) == mouse_button_flag::NONE);
        CHECK(fresh.mouse == point_t{ 0, 0 });

        // The key section is additive: the mouse contract is untouched.
        interaction_t mouse_only;
        mouse_only.mouse = point_t{ 3, 4 };
        mouse_only.mouse_pressed = true;
        CHECK(mouse_only.key == 0);
        CHECK(mouse_only.mouse_pressed);

        // The focus/paint handlers are PROTECTED virtuals, internal tree hooks, not scriptable API.
        // They must stay out of widget_t's reflected table — a reflected virtual would add an entry to
        // every derived class's table (the W1/W2 lesson). The scan is by NAME, so it also catches a
        // handler that was annotated differently.
        probe_widget_t probe;
        const hwshqtb::metaobject::meta_object_t* const meta = probe.meta_object();
        CHECK(meta != nullptr);
        CHECK(meta->class_name() == "widget_t");
        const auto has_method_named = [meta](const char* name) {
            for (std::size_t index = 0; index < meta->method_count(); ++index) {
                if (meta->method(static_cast<hwshqtb::metaobject::index_t>(index)).name() == name) {
                    return true;
                }
            }
            return false;
        };
        CHECK(!has_method_named("focused_event"));
        CHECK(!has_method_named("paint_event"));
    }

    // ---- (1) hit + bubble: button -> panel (translated) -> root, first true stops ----
    {
        scene_t scene;
        world_t& world = scene.world;
        CHECK(world.focus_item() == nullptr);
        CHECK(world.mouse_target() == nullptr);

        clear_log();
        CHECK(!world.dispatch_input(move_to(point_t{ 50, 70 })));
        CHECK(log().size() == 3);
        CHECK(log()[0].widget == &scene.button);
        CHECK(log()[0].in.mouse == point_t{ 10, 10 });
        CHECK(log()[0].in.hovered);
        CHECK(log()[1].widget == &scene.panel);
        CHECK(log()[1].in.mouse == point_t{ 40, 50 });
        CHECK(log()[1].in.hovered);
        CHECK(log()[2].widget == &scene.root);
        CHECK(log()[2].in.mouse == point_t{ 50, 70 });
        CHECK(log()[2].in.hovered);
        CHECK(scene.button.mouse_steps == 1);
        CHECK(scene.panel.mouse_steps == 1);
        CHECK(scene.root.mouse_steps == 1);

        // The panel consumes: the chain stops there and the root never sees the step.
        scene.panel.consume = true;
        clear_log();
        CHECK(world.dispatch_input(move_to(point_t{ 50, 70 })));
        CHECK(log().size() == 2);
        CHECK(log()[1].widget == &scene.panel);
        CHECK(scene.root.mouse_steps == 1);

        // The button consumes: it is the only widget that sees the step.
        scene.button.consume = true;
        clear_log();
        CHECK(world.dispatch_input(move_to(point_t{ 50, 70 })));
        CHECK(log().size() == 1);
        CHECK(log()[0].widget == &scene.button);
    }

    // ---- (2) inside the panel, outside the button: the panel (and up) only ----
    {
        scene_t scene;
        clear_log();
        CHECK(!scene.world.dispatch_input(move_to(point_t{ 15, 25 })));
        CHECK(log().size() == 2);
        CHECK(log()[0].widget == &scene.panel);
        CHECK(log()[0].in.mouse == point_t{ 5, 5 });
        CHECK(log()[1].widget == &scene.root);
        CHECK(scene.button.mouse_steps == 0);
    }
    {
        // Outside the root: nobody sees anything (a fresh world, so no hover-out is due either).
        scene_t scene;
        clear_log();
        CHECK(!scene.world.dispatch_input(move_to(point_t{ 500, 400 })));
        CHECK(log().empty());
    }

    // ---- (3) reverse order: the later overlapping child wins, the deepest widget is the target ----
    {
        probe_widget_t& root = *new probe_widget_t;
        root.set_geometry(rect_t{ 0, 0, 200, 200 });
        probe_widget_t& first = *new probe_widget_t{ &root };
        first.set_geometry(rect_t{ 10, 10, 100, 100 });
        probe_widget_t& second = *new probe_widget_t{ &root };
        second.set_geometry(rect_t{ 20, 20, 100, 100 });   // added later: on top
        probe_widget_t& deep = *new probe_widget_t{ &second };
        deep.set_geometry(rect_t{ 5, 5, 20, 20 });         // (25,25)-(45,45) in root coordinates
        world_t world;
        world.add_item(&root);

        // A hover change is reported by its own event (it does not add a delivery to the log), so one
        // world answers all three cases.
        clear_log();
        world.dispatch_input(move_to(point_t{ 30, 30 }));
        CHECK(log().size() == 3);
        CHECK(log()[0].widget == &deep);    // the point is inside it
        CHECK(log()[1].widget == &second);  // bubbling: parent coordinates
        CHECK(log()[2].widget == &root);

        // (22,22) is inside both first and second but outside deep -> the later child wins.
        clear_log();
        world.dispatch_input(move_to(point_t{ 22, 22 }));
        CHECK(log().size() == 2);
        CHECK(log()[0].widget == &second);
        CHECK(log()[1].widget == &root);

        // Hiding the later child exposes the earlier one (the hidden subtree goes with it).
        second.set_visible(false);
        clear_log();
        world.dispatch_input(move_to(point_t{ 22, 22 }));
        CHECK(log().size() == 2);
        CHECK(log()[0].widget == &first);
        CHECK(log()[1].widget == &root);
        (void)deep;
    }

    // ---- (4) invisible / disabled widgets and their whole subtrees are skipped ----
    {
        probe_widget_t& root = *new probe_widget_t;
        root.set_geometry(rect_t{ 0, 0, 300, 300 });
        probe_widget_t& box = *new probe_widget_t{ &root };
        box.set_geometry(rect_t{ 10, 10, 100, 100 });
        probe_widget_t& child = *new probe_widget_t{ &box };
        child.set_geometry(rect_t{ 5, 5, 40, 40 });        // (15,15)-(55,55) in root coordinates
        probe_widget_t& other = *new probe_widget_t{ &root };
        other.set_geometry(rect_t{ 150, 150, 100, 100 });
        world_t world;
        world.add_item(&root);

        {
            // Both the hidden box and its child are skipped: the root itself is the hit.
            box.set_visible(false);
            clear_log();
            world.dispatch_input(move_to(point_t{ 20, 20 }));
            CHECK(log().size() == 1);
            CHECK(log()[0].widget == &root);
            CHECK(box.mouse_steps == 0);
            CHECK(child.mouse_steps == 0);
        }
        {
            // A disabled box hides its subtree too.
            box.set_visible(true);
            box.set_enabled(false);
            clear_log();
            world.dispatch_input(move_to(point_t{ 20, 20 }));
            CHECK(log().size() == 1);
            CHECK(log()[0].widget == &root);
            CHECK(child.mouse_steps == 0);
        }
        {
            // Enabled again: the deepest widget is back.
            box.set_enabled(true);
            clear_log();
            world.dispatch_input(move_to(point_t{ 20, 20 }));
            CHECK(log().size() == 3);
            CHECK(log()[0].widget == &child);
            CHECK(log()[1].widget == &box);
            CHECK(log()[2].widget == &root);
        }
        {
            // A disabled sibling is skipped; the other one keeps its own point.
            other.set_enabled(false);
            clear_log();
            world.dispatch_input(move_to(point_t{ 160, 160 }));
            CHECK(log().size() == 1);
            CHECK(log()[0].widget == &root);
            CHECK(other.mouse_steps == 0);
        }
    }

    // ---- (5) implicit grab: press (consumed), move far outside, release -> all three reach it ----
    {
        scene_t scene;
        world_t& world = scene.world;
        scene.button.consume = true;

        interaction_t press;
        press.mouse = point_t{ 50, 70 };
        press.buttons = mouse_button_flag::LEFT;
        press.mouse_pressed = true;
        clear_log();
        CHECK(world.dispatch_input(press));
        CHECK(world.mouse_target() == &scene.button);
        CHECK(scene.button.presses == 1);

        // Far outside every widget: the grabbed button still owns the pointer.
        clear_log();
        interaction_t drag = move_to(point_t{ 350, 250 });
        drag.buttons = mouse_button_flag::LEFT;
        CHECK(world.dispatch_input(drag));
        CHECK(log().size() == 1);                              // the button only: no panel, no root
        CHECK(log()[0].widget == &scene.button);
        CHECK(log()[0].in.mouse == point_t{ 310, 190 });       // (350,250) - (40,60)
        CHECK(!log()[0].in.hovered);                           // the pointer left its rectangle
        CHECK(log()[0].in.mouse_down);
        CHECK(world.mouse_target() == &scene.button);          // still grabbed until the release

        // The release reaches the button too, and the grab ends after it.
        clear_log();
        interaction_t release = move_to(point_t{ 350, 250 });
        release.mouse_released = true;
        CHECK(world.dispatch_input(release));
        CHECK(log().size() == 1);
        CHECK(log()[0].widget == &scene.button);
        CHECK(log()[0].in.mouse_released);
        CHECK(world.mouse_target() == nullptr);

        // A release that the grabbed widget does NOT consume still ends the grab (and bubbles up).
        CHECK(world.dispatch_input(press));
        CHECK(world.mouse_target() == &scene.button);
        scene.button.consume = false;
        scene.panel.consume = true;
        clear_log();
        CHECK(world.dispatch_input(release));
        CHECK(log()[0].widget == &scene.button);   // the grab routes there first ...
        CHECK(log()[1].widget == &scene.panel);    // ... and the unhandled step bubbles
        CHECK(world.mouse_target() == nullptr);
    }

    // ---- (6) focus: depth-first chain, wrap, Shift+Tab, exactly-once hooks ----
    {
        probe_widget_t& root = *new probe_widget_t;
        root.set_geometry(rect_t{ 0, 0, 400, 300 });
        probe_widget_t& panel = *new probe_widget_t{ &root };
        probe_widget_t& b1 = *new probe_widget_t{ &panel };
        probe_widget_t& b2 = *new probe_widget_t{ &panel };
        probe_widget_t& b3 = *new probe_widget_t{ &panel };
        probe_widget_t& hidden_box = *new probe_widget_t{ &root };
        probe_widget_t& hidden_child = *new probe_widget_t{ &hidden_box };
        probe_widget_t& disabled_box = *new probe_widget_t{ &root };
        probe_widget_t& nested = *new probe_widget_t{ &root };
        probe_widget_t& n1 = *new probe_widget_t{ &nested };
        world_t world;
        world.add_item(&root);

        b1.set_focus_policy(focus_policy_enum::STRONG_FOCUS);
        b2.set_focus_policy(focus_policy_enum::CLICK_FOCUS);
        b3.set_focus_policy(focus_policy_enum::TAB_FOCUS);
        hidden_box.set_focus_policy(focus_policy_enum::STRONG_FOCUS);
        hidden_child.set_focus_policy(focus_policy_enum::STRONG_FOCUS);
        disabled_box.set_focus_policy(focus_policy_enum::STRONG_FOCUS);
        n1.set_focus_policy(focus_policy_enum::STRONG_FOCUS);
        hidden_box.set_visible(false);
        disabled_box.set_enabled(false);

        // The policy / focusability matrix first.
        CHECK(root.focus_policy() == focus_policy_enum::NO_FOCUS);   // nothing focusable by accident
        CHECK(!root.is_focusable());
        CHECK(b1.is_focusable());
        CHECK(!hidden_box.is_focusable());
        CHECK(!hidden_child.is_focusable());                      // under a hidden parent
        CHECK(!disabled_box.is_focusable());

        CHECK(world.focus_item() == nullptr);

        // Tab enters the chain at its first widget.
        CHECK(world.dispatch_input(tab(false)));
        CHECK(world.focus_item() == &b1);
        CHECK(b1.focused());
        CHECK(b1.focus_ins == 1);
        CHECK(b1.focus_outs == 0);

        CHECK(world.dispatch_input(tab(false)));
        CHECK(world.focus_item() == &b2);                       // click_focus is tab-reachable
        CHECK(b1.focus_outs == 1);
        CHECK(!b1.focused());
        CHECK(b2.focus_ins == 1);

        CHECK(world.dispatch_input(tab(false)));
        CHECK(world.focus_item() == &b3);
        CHECK(world.dispatch_input(tab(false)));
        CHECK(world.focus_item() == &n1);                       // hidden/disabled subtrees skipped
        CHECK(world.dispatch_input(tab(false)));
        CHECK(world.focus_item() == &b1);                       // wraps around
        CHECK(b1.focus_ins == 2);
        CHECK(b1.focus_outs == 1);
        CHECK(b1.focused());

        // Shift+Tab goes backwards, wrapping too.
        CHECK(world.dispatch_input(tab(true)));
        CHECK(world.focus_item() == &n1);
        CHECK(b1.focus_outs == 2);
        CHECK(n1.focus_ins == 2);
        CHECK(world.dispatch_input(tab(true)));
        CHECK(world.focus_item() == &b3);
        CHECK(world.dispatch_input(tab(true)));
        CHECK(world.focus_item() == &b2);

        // Exactly one focus_in per focus_out (plus the one widget that still holds it).
        const probe_widget_t* const all[] = { &root, &panel, &b1, &b2, &b3, &hidden_box,
                                              &hidden_child, &disabled_box, &nested, &n1 };
        int ins = 0;
        int outs = 0;
        for (const probe_widget_t* widget : all) {
            ins += widget->focus_ins;
            outs += widget->focus_outs;
            CHECK(widget->focused() == (world.focus_item() == widget));
        }
        CHECK(ins == outs + 1);
        CHECK(root.focus_ins == 0 && panel.focus_ins == 0);
        CHECK(hidden_box.focus_ins == 0 && hidden_child.focus_ins == 0);
        CHECK(disabled_box.focus_ins == 0);

        // A key step goes to the focused widget FIRST, Tab included: a control that consumes keys
        // keeps Tab (the session's Tab handling is only the fallback). The probes have already seen
        // the earlier Tabs, so compare the DELTA.
        b1.consume = true;
        world.set_focus(&b1);
        const int b1_keys_before = b1.key_steps;
        clear_log();
        CHECK(world.dispatch_input(tab(false)));
        CHECK(world.focus_item() == &b1);            // the control consumed the step
        CHECK(log().size() == 1);
        CHECK(log()[0].widget == &b1);
        CHECK(log()[0].in.key == interaction_t::tab_key);
        CHECK(b1.key_steps == b1_keys_before + 1);
        b1.consume = false;

        // With a non-consuming focus the session still moves: Tab is its fallback.
        world.set_focus(&b1);
        const int b1_keys_fallback = b1.key_steps;
        clear_log();
        CHECK(world.dispatch_input(tab(false)));
        CHECK(world.focus_item() == &b2);
        CHECK(log().size() == 1);                       // only the focused widget was asked
        CHECK(b1.key_steps == b1_keys_fallback + 1);

        // A focus that stops being focusable is dropped IMMEDIATELY, by the setter that made it
        // unfocusable (one focus_out); no later input step is needed.
        world.set_focus(&b2);
        const int outs_before = b2.focus_outs;
        b2.set_visible(false);
        CHECK(b2.focus_outs == outs_before + 1);
        CHECK(world.focus_item() == nullptr);
        CHECK(!b2.focused());
        clear_log();
        CHECK(!world.dispatch_input(move_to(point_t{ 1, 1 })));
        CHECK(world.focus_item() == nullptr);
    }

    // ---- (7) keys: nobody without focus, exactly one widget with focus ----
    {
        scene_t scene;
        world_t& world = scene.world;

        interaction_t key;
        key.key = 65;   // 'A'
        key.key_pressed = true;
        clear_log();
        CHECK(!world.dispatch_input(key));       // no focus: the key is delivered to nobody
        CHECK(log().empty());

        scene.button.set_focus_policy(focus_policy_enum::STRONG_FOCUS);
        world.set_focus(&scene.button);
        clear_log();
        CHECK(!world.dispatch_input(key));       // the button does not consume keys ...
        CHECK(log().size() == 1);                // ... but exactly one widget SAW it
        CHECK(log()[0].widget == &scene.button);
        CHECK(log()[0].in.key == 65);
        CHECK(log()[0].in.key_pressed);
        // The key is plane-less: it arrives as the INPUT event, never as the pointer event.
        CHECK(!log()[0].device);
        CHECK(scene.panel.key_steps == 0);             // keys do not bubble
        CHECK(scene.root.key_steps == 0);

        interaction_t up;
        up.key = 65;
        up.key_released = true;
        clear_log();
        world.dispatch_input(up);
        CHECK(log().size() == 1);
        CHECK(log()[0].widget == &scene.button);
        CHECK(log()[0].in.key_released);
        CHECK(!log()[0].in.key_pressed);
        CHECK(scene.button.last_key == 65);
    }

    // ---- (8) item targets: a non-widget item is hit, consumes, grabs, and is a focus station ----
    {
        scene_t scene;
        world_t& world = scene.world;
        // Root-local geometry {250, 200, 100, 80}: outside panel/button, and added last, so the
        // reverse hit test asks it first.
        item_probe_t item{ &scene.root, rect_t{ 250, 200, 100, 80 } };
        CHECK(item.geometry() == rect_t{ 250, 200, 100, 80 });

        interaction_t press = move_to(point_t{ 260, 210 });
        press.buttons = mouse_button_flag::LEFT;
        press.mouse_pressed = true;
        clear_log();
        CHECK(world.dispatch_input(press));
        CHECK(item.steps == 1);
        CHECK(log().empty());                              // the widget chain saw nothing
        CHECK(scene.button.mouse_steps == 0);              // ... confirmed by the widget counters
        CHECK(world.mouse_target() == &item);              // the grab target is an item now

        // The release is delivered to the grabbed item even outside its rectangle.
        interaction_t release = move_to(point_t{ 390, 290 });
        release.mouse_released = true;
        clear_log();
        CHECK(world.dispatch_input(release));
        CHECK(item.steps == 2);
        CHECK(log().empty());
        CHECK(scene.root.mouse_steps == 0);
        CHECK(world.mouse_target() == nullptr);            // the release ended the grab

        // The delivery cursor is the WORLD's own state: a press points it at the delivery target and
        // a second output reads that same pointer back.
        CHECK(world.dispatch_input(press));
        CHECK(world.mouse_target() == &item);

        // While the cursor is set, a press over ANOTHER item is delivered to its target: the cursor
        // wins over the hit test, and consumption is irrelevant here.
        const int steps_after_press = item.steps;
        clear_log();
        CHECK(world.dispatch_input(press_at(point_t{ 50, 70 })));   // inside scene.button
        CHECK(item.steps == steps_after_press + 1);
        CHECK(log().empty());                                  // the widget under the pointer saw nothing
        CHECK(scene.button.presses == 0);
        CHECK(world.mouse_target() == &item);

        // The release ends the grab.
        (void)world.dispatch_input(release);
        CHECK(world.mouse_target() == nullptr);

        // Focus is a session fact: this non-widget item can itself be a focus station. It stores no
        // flag — the world's cursor is the truth — so the probe records the events.
        item.set_focus_policy(focus_policy_enum::TAB_FOCUS);
        item.set_focused(true);                            // the request side: the nearest world
        CHECK(world.focus_item() == &item);
        CHECK(item.focus_events == 1);
        CHECK(item.last_has_focus);
        clear_log();
        const int steps_before_tab = item.steps;
        CHECK(world.dispatch_input(tab(false)));           // the item consumes every step, Tab too
        CHECK(item.steps == steps_before_tab + 1);
        CHECK(world.focus_item() == &item);                // the focus stayed on the item
        item.set_focus_policy(focus_policy_enum::NO_FOCUS);
        CHECK(item.focus_events == 2);                    // lowering the policy drops the focus
        CHECK(!item.last_has_focus);
        CHECK(world.focus_item() == nullptr);
    }

    // ---- (9) the two focus APIs: request side on the item, management side on the world ----
    {
        scene_t scene;
        world_t& world = scene.world;

        // Request side: item_t::set_focused() walks the parent chain to the world.
        scene.button.set_focus_policy(focus_policy_enum::STRONG_FOCUS);
        scene.button.set_focused(true);
        CHECK(world.focus_item() == &scene.button);
        CHECK(scene.button.focused());
        CHECK(scene.button.focus_ins == 1);
        CHECK(scene.button.focus_outs == 0);

        // The management side can focus the same item again: no real change, no events.
        world.set_focus(&scene.button);
        CHECK(scene.button.focus_ins == 1);
        CHECK(scene.button.focus_outs == 0);

        // Request side clear: only the holder gives the focus back.
        scene.panel.set_focused(false);                // panel is not the focus: a no-op
        CHECK(world.focus_item() == &scene.button);
        scene.button.set_focused(false);
        CHECK(world.focus_item() == nullptr);
        CHECK(!scene.button.focused());
        CHECK(scene.button.focus_outs == 1);

        // An invalid request (a no_focus item) changes nothing.
        world.set_focus(&scene.panel);
        CHECK(world.focus_item() == nullptr);
        CHECK(!scene.panel.focused());

        // world.set_focus(nullptr) clears whatever holds the focus.
        world.set_focus(&scene.button);
        CHECK(world.focus_item() == &scene.button);
        world.set_focus(nullptr);
        CHECK(world.focus_item() == nullptr);
        CHECK(!scene.button.focused());

        // The default policy is SINGLE focus: the old focus is reported lost before the new gains it.
        scene.button.set_focus_policy(focus_policy_enum::STRONG_FOCUS);
        scene.panel.set_focus_policy(focus_policy_enum::STRONG_FOCUS);
        world.set_focus(&scene.button);
        const int button_outs = scene.button.focus_outs;
        world.set_focus(&scene.panel);
        CHECK(world.focus_item() == &scene.panel);
        CHECK(scene.button.focus_outs == button_outs + 1);
        CHECK(!scene.button.focused());
        CHECK(scene.panel.focus_ins == 1);

        // A focus that cannot hold it (disabled) is refused by the world's validation.
        scene.button.set_enabled(false);
        world.set_focus(&scene.button);
        CHECK(world.focus_item() == &scene.panel);
        scene.button.set_enabled(true);
    }
    {
        // No world attached: set_focused() is a documented no-op, and nothing crashes.
        probe_widget_t orphan;
        orphan.set_focus_policy(focus_policy_enum::STRONG_FOCUS);
        CHECK(orphan.is_focusable());
        orphan.set_focused(true);
        CHECK(!orphan.focused());
        CHECK(orphan.focus_ins == 0);
        orphan.set_focused(false);
        CHECK(!orphan.focused());
        CHECK(orphan.focus_outs == 0);
    }

    // ---- (10) click focus: a press edge focuses the nearest click-focusable item ----
    {
        probe_widget_t& root = *new probe_widget_t;
        root.set_geometry(rect_t{ 0, 0, 400, 300 });
        probe_widget_t& panel = *new probe_widget_t{ &root };
        panel.set_geometry(rect_t{ 0, 0, 400, 100 });
        probe_widget_t& strong = *new probe_widget_t{ &panel };
        strong.set_geometry(rect_t{ 10, 10, 80, 30 });
        strong.set_focus_policy(focus_policy_enum::STRONG_FOCUS);
        probe_widget_t& click_only = *new probe_widget_t{ &panel };
        click_only.set_geometry(rect_t{ 100, 10, 80, 30 });
        click_only.set_focus_policy(focus_policy_enum::CLICK_FOCUS);
        probe_widget_t& tab_only = *new probe_widget_t{ &panel };
        tab_only.set_geometry(rect_t{ 190, 10, 80, 30 });
        tab_only.set_focus_policy(focus_policy_enum::TAB_FOCUS);
        probe_widget_t& passive = *new probe_widget_t{ &panel };
        passive.set_geometry(rect_t{ 10, 50, 80, 30 });   // no_focus by default
        probe_widget_t& disabled = *new probe_widget_t{ &panel };
        disabled.set_geometry(rect_t{ 100, 50, 80, 30 });
        disabled.set_focus_policy(focus_policy_enum::STRONG_FOCUS);
        disabled.set_enabled(false);

        // A click-focusable container whose child must NOT become the focus item: the walk goes UP.
        probe_widget_t& container = *new probe_widget_t{ &root };
        container.set_geometry(rect_t{ 0, 120, 200, 100 });
        container.set_focus_policy(focus_policy_enum::STRONG_FOCUS);
        probe_widget_t& child = *new probe_widget_t{ &container };
        child.set_geometry(rect_t{ 10, 10, 80, 30 });     // no_focus
        world_t world;
        world.add_item(&root);

        CHECK(root.focus_policy() == focus_policy_enum::NO_FOCUS);
        CHECK(world.focus_item() == nullptr);

        // The press focuses the STRONG_FOCUS probe before its own device_event() (press_focused) and is
        // still delivered as an unconsumed step: focus is not consumption.
        CHECK(!world.dispatch_input(press_at(point_t{ 50, 25 })));
        CHECK(world.focus_item() == &strong);
        CHECK(strong.focused());
        CHECK(strong.focus_ins == 1);
        CHECK(strong.focus_outs == 0);
        CHECK(strong.press_focused);
        // The press TOOK the delivery cursor (the implicit grab does not depend on consumption); the
        // release gives it back, so each later press is hit-tested again.
        CHECK(world.mouse_target() == &strong);
        CHECK(!world.dispatch_input(release_at(point_t{ 50, 25 })));
        CHECK(world.mouse_target() == nullptr);

        // A second press on the same item is not a real focus change: no second focus_in.
        CHECK(!world.dispatch_input(press_at(point_t{ 50, 25 })));
        CHECK(world.focus_item() == &strong);
        CHECK(strong.focus_ins == 1);
        CHECK(strong.focus_outs == 0);
        (void)world.dispatch_input(release_at(point_t{ 50, 25 }));

        // CLICK_FOCUS moves the focus too; the old item receives exactly one focus_out.
        CHECK(!world.dispatch_input(press_at(point_t{ 140, 25 })));
        CHECK(world.focus_item() == &click_only);
        CHECK(!strong.focused());
        CHECK(strong.focus_outs == 1);
        CHECK(click_only.focused());
        CHECK(click_only.focus_ins == 1);
        CHECK(click_only.press_focused);
        (void)world.dispatch_input(release_at(point_t{ 140, 25 }));

        // TAB_FOCUS is Tab-only: a press does not move the focus to it.
        CHECK(!world.dispatch_input(press_at(point_t{ 230, 25 })));
        CHECK(world.focus_item() == &click_only);
        CHECK(tab_only.focus_ins == 0);
        (void)world.dispatch_input(release_at(point_t{ 230, 25 }));

        // NO_FOCUS (a label-like passive item) and a DISABLED focusable item change nothing.
        CHECK(!world.dispatch_input(press_at(point_t{ 50, 65 })));
        CHECK(world.focus_item() == &click_only);
        CHECK(passive.focus_ins == 0);
        (void)world.dispatch_input(release_at(point_t{ 50, 65 }));
        CHECK(!world.dispatch_input(press_at(point_t{ 140, 65 })));
        CHECK(world.focus_item() == &click_only);
        CHECK(disabled.focus_ins == 0);
        (void)world.dispatch_input(release_at(point_t{ 140, 65 }));

        // Blank space inside the panel, and a press outside the whole tree, leave it untouched.
        CHECK(!world.dispatch_input(press_at(point_t{ 350, 80 })));
        CHECK(world.focus_item() == &click_only);
        (void)world.dispatch_input(release_at(point_t{ 350, 80 }));
        CHECK(!world.dispatch_input(press_at(point_t{ 900, 900 })));
        CHECK(world.focus_item() == &click_only);
        (void)world.dispatch_input(release_at(point_t{ 900, 900 }));

        // The walk follows the ITEM parent chain: the hit is the no_focus child, the focus goes to
        // its click-focusable container, and the container sees it in its own device_event().
        CHECK(!world.dispatch_input(press_at(point_t{ 20, 140 })));
        CHECK(world.focus_item() == &container);
        CHECK(container.focused());
        CHECK(container.focus_ins == 1);
        CHECK(container.press_focused);
        CHECK(child.focus_ins == 0);
        CHECK(!child.focused());
        (void)world.dispatch_input(release_at(point_t{ 20, 140 }));

        // Only the PRESS edge focuses: a move or a release over another click-focusable item does
        // not move the focus.
        world.set_focus(nullptr);
        CHECK(!world.dispatch_input(move_to(point_t{ 50, 25 })));
        CHECK(world.focus_item() == nullptr);
        CHECK(!world.dispatch_input(release_at(point_t{ 140, 25 })));
        CHECK(world.focus_item() == nullptr);

        // The two focus mechanisms compose: Tab continues from the item a click focused.
        CHECK(!world.dispatch_input(press_at(point_t{ 50, 25 })));
        CHECK(world.focus_item() == &strong);
        CHECK(world.dispatch_input(tab(false)));
        CHECK(world.focus_item() == &click_only);
    }

    // ---- (10b) the content root itself is click-focusable: a press on the root's own area focuses
    //      it (the root is the deepest hit when no child claims the point) ----
    {
        probe_widget_t& click_root = *new probe_widget_t;
        click_root.set_geometry(rect_t{ 0, 0, 100, 100 });
        click_root.set_focus_policy(focus_policy_enum::CLICK_FOCUS);
        world_t world;
        world.add_item(&click_root);
        CHECK(!world.dispatch_input(press_at(point_t{ 5, 5 })));
        CHECK(world.focus_item() == &click_root);
        CHECK(click_root.focused());
        CHECK(click_root.focus_ins == 1);
        CHECK(click_root.press_focused);
    }

    // ---- the session's own choices: the hover report and guarded pointers ----
    {
        scene_t scene;
        world_t& world = scene.world;

        // Enter the button: it is hovered, and the authority reports the change as an EVENT (hover is
        // a widget state, not a field of either payload).
        world.dispatch_input(move_to(point_t{ 50, 70 }));
        CHECK(scene.button.hovered_steps == 1);
        CHECK(scene.button.hover_events == 1);
        CHECK(scene.button.last_hovered);

        // Move to the panel: the button is told hovered == false with ONE hovered_event_t, BEFORE the
        // panel sees the step. A hover change is not an interaction step, so it adds nothing to the
        // delivery log; the return value is still false (nothing consumed).
        clear_log();
        CHECK(!world.dispatch_input(move_to(point_t{ 15, 25 })));
        CHECK(log().size() == 2);
        CHECK(log()[0].widget == &scene.panel);
        CHECK(log()[0].device);
        CHECK(log()[0].in.hovered);
        CHECK(log()[1].widget == &scene.root);
        CHECK(scene.button.hover_events == 2);
        CHECK(!scene.button.last_hovered);
        CHECK(scene.button.unhovered_steps == 0); // no synthetic pointer delivery
        CHECK(scene.panel.hover_events == 1);
        CHECK(scene.panel.last_hovered);

        // Leaving the root clears the hover of the last hovered widget as well: the pointer step
        // reaches nobody, and only the hover report is sent.
        clear_log();
        CHECK(!world.dispatch_input(move_to(point_t{ 900, 900 })));
        CHECK(log().empty());
        CHECK(scene.panel.hover_events == 2);
        CHECK(!scene.panel.last_hovered);

        // Guarded pointers: deleting the focused/grabbed widget turns them null, not dangling.
        auto* const doomed = new probe_widget_t{ &scene.root };
        doomed->set_geometry(rect_t{ 200, 200, 50, 50 });
        doomed->set_focus_policy(focus_policy_enum::STRONG_FOCUS);
        world.set_focus(doomed);
        CHECK(world.focus_item() == doomed);
        delete doomed;
        CHECK(world.focus_item() == nullptr);
    }

    // ---- (11) the stored world pointer: the parent-side hooks stamp (and clear) whole subtrees ----
    {
        const auto agrees = [](const item_t& item) {
            return item.world() == world_named_by_chain(item);
        };

        // A world is NOT an item: it cannot be a node of any tree, so it neither belongs to a world
        // nor carries the item-level state (the compile-time pin is the static_assert above).
        world_t worldless;
        CHECK(!worldless.is_item());
        CHECK(worldless.parent() == nullptr);
        // The rebase kept the meta-object chain intact: world_t is still a registered OBJECT class,
        // now directly under object_t. It keeps object_t's property table and has no item row.
        const hwshqtb::metaobject::meta_object_t* const world_meta = worldless.meta_object();
        CHECK(world_meta == &world_t::static_meta_object);
        CHECK(world_meta->class_name() == "world_t");
        CHECK(world_meta->super_class() == &hwshqtb::metaobject::object_t::static_meta_object);
        CHECK(worldless.inherits("object_t"));
        CHECK(!worldless.inherits("item_t"));
        widget_t unattached;
        CHECK(unattached.world() == nullptr);
        CHECK(agrees(unattached));

        // The top-level hook: an item attached STRAIGHT to a world names it (not only an item adopted
        // through add_item()).
        world_t direct_world;
        widget_t& direct_top = *new widget_t;
        CHECK(direct_top.world() == nullptr);
        direct_top.set_parent(&direct_world);
        CHECK(direct_top.world() == &direct_world);
        CHECK(agrees(direct_top));

        // (a) the subtree is built FIRST and the world is attached after: the whole existing
        //     subtree adopts the world.
        world_t first_world;
        widget_t& root = *new widget_t;
        widget_t& panel = *new widget_t{ &root };
        widget_t& button = *new widget_t{ &panel };
        CHECK(root.world() == nullptr);
        CHECK(button.world() == nullptr);
        first_world.add_item(&root);
        CHECK(root.world() == &first_world);
        CHECK(panel.world() == &first_world);
        CHECK(button.world() == &first_world);
        CHECK(agrees(root) && agrees(panel) && agrees(button));

        // (b) a child attached AFTER the tree is in a world: the item hook stamps the new subtree.
        widget_t& late = *new widget_t{ &panel };
        CHECK(late.world() == &first_world);
        CHECK(agrees(late));

        // (c) detaching a subtree from the world clears the WHOLE subtree, not just the cut root.
        panel.set_parent(nullptr);
        CHECK(panel.world() == nullptr);
        CHECK(button.world() == nullptr);
        CHECK(late.world() == nullptr);
        CHECK(root.world() == &first_world); // the rest of the world is untouched
        CHECK(agrees(panel) && agrees(button) && agrees(late));

        // (d) attaching the detached subtree to ANOTHER world switches the whole subtree over.
        world_t second_world;
        widget_t& second_root = *new widget_t;
        second_world.add_item(&second_root);
        panel.set_parent(&second_root);
        CHECK(panel.world() == &second_world);
        CHECK(button.world() == &second_world);
        CHECK(late.world() == &second_world);
        CHECK(agrees(panel) && agrees(button) && agrees(late));

        // A single set_parent() across two worlds performs both writes: the old parent clears the
        // subtree and the new parent stamps it with the new world.
        world_t source_world;
        world_t target_world;
        widget_t& source_root = *new widget_t;
        widget_t& target_root = *new widget_t;
        source_world.add_item(&source_root);
        target_world.add_item(&target_root);
        widget_t& migrating = *new widget_t{ &source_root };
        widget_t& migrating_child = *new widget_t{ &migrating };
        CHECK(migrating.world() == &source_world);
        migrating.set_parent(&target_root);
        CHECK(migrating.world() == &target_world);
        CHECK(migrating_child.world() == &target_world);
        CHECK(agrees(migrating) && agrees(migrating_child));

        // An item whose object parent is neither an item nor a world belongs to none: a plain
        // object_t cannot name a world, exactly like the parent-chain rule.
        ::hwshqtb::metaobject::object_t plain;
        widget_t& under_plain = *new widget_t;
        under_plain.set_parent(&plain);
        CHECK(under_plain.world() == nullptr);
        CHECK(agrees(under_plain));
        under_plain.set_parent(nullptr);
        delete &under_plain;
    }

    // ---- (12) the top-level content list: order, ownership and explicit replacement ----
    {
        // An empty world: no top-level item, so item_at() names nothing and an input step finds no
        // tree to route into.
        world_t world;
        CHECK(world.item_count() == 0);
        CHECK(world.item_at(0) == nullptr);
        CHECK(world.children().empty()); // no top-level entry is an object child either
        CHECK(!world.dispatch_input(press_at(point_t{ 10, 10 })));
        world.add_item(nullptr); // nullptr is a documented no-op
        CHECK(world.item_count() == 0);

        // add_item() adopts the item as an item CHILD of this world (the object tree owns it) and
        // stamps it with this world; the list index is the drawing order.
        auto& below = *new ordered_probe_t{ rect_t{ 0, 0, 100, 80 } };
        auto& above = *new ordered_probe_t{ rect_t{ 0, 0, 100, 80 } };
        below.set_focus_policy(focus_policy_enum::STRONG_FOCUS);
        above.set_focus_policy(focus_policy_enum::STRONG_FOCUS);
        world.add_item(&below);
        CHECK(world.item_count() == 1);
        CHECK(world.item_at(0) == &below);
        CHECK(world.item_at(1) == nullptr);
        CHECK(world.children().size() == 1); // the adopted entry is an object child
        CHECK(below.parent() == &world);
        CHECK(below.world() == &world);
        world.add_item(&above);
        CHECK(world.item_count() == 2);
        CHECK(world.item_at(0) == &below);
        CHECK(world.item_at(1) == &above);
        CHECK(world.item_at(2) == nullptr);
        CHECK(above.parent() == &world);
        CHECK(above.world() == &world);
        // A subtree attached after its root was adopted inherits the world through the item hook.
        auto& above_child = *new ordered_probe_t{ rect_t{ 0, 0, 40, 20 } };
        above_child.set_parent(&above);
        CHECK(above_child.world() == &world);

        // Adding an item that is already a top-level item of this world neither duplicates it nor
        // reorders the list (the list is the drawing order).
        world.add_item(&below);
        CHECK(world.item_count() == 2);
        CHECK(world.item_at(0) == &below);
        CHECK(world.item_at(1) == &above);

        // Painting walks the list in order: below first, above second; a hidden item is skipped.
        image_t image{ 100, 80 };
        painter_t painter{ image };
        CHECK(painter.begin());
        paint_event_t pass{ painter, region_t{ rect_t{ 0, 0, 100, 80 } } };
        ordered_probe_t::painted().clear();
        world.paint_event(&pass);
        CHECK(ordered_probe_t::painted().size() == 2);
        CHECK(ordered_probe_t::painted()[0] == &below);
        CHECK(ordered_probe_t::painted()[1] == &above);
        above.set_visible(false);
        ordered_probe_t::painted().clear();
        world.paint_event(&pass);
        CHECK(ordered_probe_t::painted().size() == 1);
        CHECK(ordered_probe_t::painted()[0] == &below);
        above.set_visible(true);
        CHECK(painter.end());

        // Hit testing walks the list in REVERSE: the last item is on top and wins a ray both items
        // claim; a ray outside every item is a MISS (a world owns no points).
        CHECK(world.hit(ray_t::from_point(point_t{ 10, 10 })) == &above);
        CHECK(world.hit(ray_t::from_point(point_t{ 200, 10 })) == nullptr);
        above.set_visible(false);
        CHECK(world.hit(ray_t::from_point(point_t{ 10, 10 })) == &below);
        above.set_visible(true);

        // The SESSION follows the same rule: a press goes to the top item only; with that item hidden
        // the item below receives it.
        below.consume = true;
        above.consume = true;
        CHECK(world.dispatch_input(press_at(point_t{ 10, 10 })));
        CHECK(above.device_steps == 1);
        CHECK(below.device_steps == 0);
        CHECK(world.mouse_target() == &above);
        (void)world.dispatch_input(release_at(point_t{ 10, 10 }));
        CHECK(above.device_steps == 2); // the release follows the grab cursor, not the hit test
        CHECK(world.mouse_target() == nullptr);
        above.set_visible(false);
        below.device_steps = 0;
        CHECK(world.dispatch_input(press_at(point_t{ 10, 10 })));
        CHECK(below.device_steps == 1);
        CHECK(above.device_steps == 2); // hidden: the press never reaches it
        (void)world.dispatch_input(release_at(point_t{ 10, 10 }));
        above.set_visible(true);

        // remove_item() only detaches: the item survives (the caller owns it), its parent and world
        // pointer are cleared over the whole subtree, the session is dropped with it, and removing it
        // again — or removing nullptr — is a no-op.
        world.set_focus(&above);
        CHECK(world.focus_item() == &above);
        world.remove_item(&above);
        CHECK(world.focus_item() == nullptr);
        CHECK(world.item_count() == 1);
        CHECK(world.item_at(0) == &below);
        CHECK(world.item_at(1) == nullptr);
        CHECK(above.parent() == nullptr);
        CHECK(above.world() == nullptr);
        CHECK(above_child.world() == nullptr);
        ::hwshqtb::metaobject::object_pointer_t<item2d_t> above_guard{ &above };
        CHECK(above_guard.data() == &above); // NOT deleted: the caller owns it now
        world.remove_item(&above);           // not in the list: no-op
        world.remove_item(nullptr);          // nullptr: no-op
        CHECK(world.item_count() == 1);
        CHECK(above_guard.data() == &above);

        // clear_items() releases EVERY top-level item without destroying any of them and drops the
        // session first.
        auto& third = *new ordered_probe_t{ rect_t{ 0, 0, 100, 80 } };
        world.add_item(&above);
        world.add_item(&third);
        CHECK(world.item_count() == 3);
        world.set_focus(&below);
        CHECK(world.focus_item() == &below);
        world.clear_items();
        CHECK(world.item_count() == 0);
        CHECK(world.item_at(0) == nullptr);
        CHECK(world.children().empty()); // clear_items() released every object child
        CHECK(world.focus_item() == nullptr);
        CHECK(below.parent() == nullptr);
        CHECK(below.world() == nullptr);
        CHECK(above.parent() == nullptr);
        CHECK(above.world() == nullptr);
        CHECK(third.parent() == nullptr);
        CHECK(third.world() == nullptr);
        CHECK(!world.dispatch_input(press_at(point_t{ 10, 10 })));
        ::hwshqtb::metaobject::object_pointer_t<item2d_t> below_guard{ &below };
        CHECK(below_guard.data() == &below); // released, not destroyed
        ordered_probe_t::painted().clear();
        delete &below;
        delete &above; // destroys above_child with it
        delete &third;
        CHECK(below_guard.data() == nullptr);
        CHECK(above_guard.data() == nullptr);

        // add_item() detaches an item that already has a parent: the old parent's child list and the
        // item's own world pointer both follow the move.
        auto& holder = *new widget_t;
        auto& moving = *new ordered_probe_t{ rect_t{ 0, 0, 20, 10 } };
        moving.set_parent(&holder);
        CHECK(moving.parent() == &holder);
        world.add_item(&moving);
        CHECK(moving.parent() == &world);
        CHECK(moving.world() == &world);
        CHECK(world.item_count() == 1);
        CHECK(holder.children().empty());
        delete &holder;

        // item_at() is the LIST position whatever the item type: the entry added first sits at index 0
        // even when it is a plain (non-2D) top-level item, and removing it makes the next entry the
        // first one.
        auto& plain = *new plain_probe_t;
        world.add_item(&plain);
        CHECK(world.item_count() == 2);
        CHECK(world.item_at(0) == &moving);
        CHECK(world.item_at(1) == &plain);
        world.remove_item(&moving);
        CHECK(world.item_at(0) == &plain);
        CHECK(world.item_at(1) == nullptr);
        CHECK(world.item_count() == 1);
        delete &moving;
        world.remove_item(&plain); // the plain item goes back to the caller, not to the world's list
        delete &plain;

        // Replacing content is explicit at the call site: clear_items() releases the old top-level
        // items and drops the session while they are still alive, the caller owns the released items
        // and destroys them, and add_item() then adopts the new root and installs this world as the
        // request receiver of its subtree.
        world_t compat;
        auto& replaced_a = *new ordered_probe_t{ rect_t{ 0, 0, 50, 40 } };
        auto& replaced_b = *new ordered_probe_t{ rect_t{ 0, 0, 60, 40 } };
        replaced_a.set_focus_policy(focus_policy_enum::STRONG_FOCUS);
        ::hwshqtb::metaobject::object_pointer_t<item2d_t> replaced_a_guard{ &replaced_a };
        ::hwshqtb::metaobject::object_pointer_t<item2d_t> replaced_b_guard{ &replaced_b };
        compat.add_item(&replaced_a);
        compat.add_item(&replaced_b);
        CHECK(compat.item_count() == 2);
        compat.set_focus(&replaced_a);
        CHECK(compat.focus_item() == &replaced_a);
        auto& successor = *new widget_t;
        successor.set_geometry(rect_t{ 7, 9, 120, 80 });
        compat.clear_items();
        CHECK(compat.item_count() == 0);
        CHECK(compat.item_at(0) == nullptr);
        CHECK(compat.focus_item() == nullptr); // the session was cleared with the old tree
        CHECK(replaced_a_guard.data() == &replaced_a); // released, not destroyed, by clear_items()
        CHECK(replaced_b_guard.data() == &replaced_b);
        CHECK(replaced_a.request_receiver() == nullptr); // the channel goes with list membership
        delete &replaced_a;
        delete &replaced_b; // the caller destroys the released old content
        CHECK(replaced_a_guard.data() == nullptr);
        CHECK(replaced_b_guard.data() == nullptr);
        compat.add_item(&successor);
        CHECK(compat.item_count() == 1);
        CHECK(compat.item_at(0) == &successor);
        CHECK(successor.parent() == &compat);
        CHECK(successor.world() == &compat);
        // The caller places the item: add_item() neither anchors it at the origin nor resizes it.
        CHECK(successor.geometry() == (rect_t{ 7, 9, 120, 80 }));
        // The channel is stored on the top-level item and NAMES this world; a descendant of the tree
        // reaches it through the item chain, so the request receiver really is the world object.
        widget_t& successor_child = *new widget_t{ &successor };
        CHECK(successor_child.request_receiver() == &compat);
        CHECK(successor.request_receiver() == &compat);
        // Adding the SAME top-level item again is a no-op: no duplicate, no reorder, the session and
        // the channel are left alone.
        successor.set_focus_policy(focus_policy_enum::STRONG_FOCUS);
        compat.set_focus(&successor);
        CHECK(compat.focus_item() == &successor);
        compat.add_item(&successor);
        CHECK(compat.focus_item() == &successor);
        CHECK(compat.item_count() == 1);
        CHECK(compat.item_at(0) == &successor);
        // The request channel does not outlive list MEMBERSHIP: clear_items() releases the tree and
        // drops the channel each released item held, so a caller-owned item can never send a frame
        // request into a world that may die first.
        compat.clear_items();
        CHECK(compat.item_count() == 0);
        CHECK(compat.item_at(0) == nullptr);
        CHECK(successor.request_receiver() == nullptr);
        CHECK(successor_child.request_receiver() == nullptr);
        // Re-adopt, so the caller-owned teardown below is what destroys the tree.
        compat.add_item(&successor);
        CHECK(successor.request_receiver() == &compat);
        // Emptying the content releases the root to the caller, which destroys it; the request channel
        // was dropped with the list membership.
        ::hwshqtb::metaobject::object_pointer_t<item2d_t> successor_guard{ &successor };
        compat.clear_items();
        CHECK(compat.item_count() == 0);
        CHECK(compat.item_at(0) == nullptr);
        CHECK(compat.focus_item() == nullptr);
        CHECK(compat.mouse_target() == nullptr);
        CHECK(successor_guard.data() == &successor); // released, not destroyed
        delete &successor; // destroys successor_child with it
        CHECK(successor_guard.data() == nullptr);

        // The world OWNS its list: destroying the world destroys every top-level item.
        ::hwshqtb::metaobject::object_pointer_t<item2d_t> owned_guard;
        {
            world_t owner;
            auto& owned = *new ordered_probe_t{ rect_t{ 0, 0, 10, 10 } };
            owned_guard = &owned;
            owner.add_item(&owned);
            CHECK(owned_guard.data() == &owned);
        }
        CHECK(owned_guard.data() == nullptr);

        // A top-level item destroyed directly leaves NO empty slot: ~object_t() removes the entry, so
        // the list still names exactly the live items in their original order.
        world_t deleting;
        auto& doomed_first = *new ordered_probe_t{ rect_t{ 0, 0, 10, 10 } };
        auto& surviving = *new ordered_probe_t{ rect_t{ 0, 0, 10, 10 } };
        deleting.add_item(&doomed_first);
        deleting.add_item(&surviving);
        CHECK(deleting.item_count() == 2);
        delete &doomed_first;
        CHECK(deleting.item_count() == 1);
        CHECK(deleting.item_at(0) == &surviving);
        CHECK(deleting.item_at(1) == nullptr);
        CHECK(deleting.hit(ray_t::from_point(point_t{ 5, 5 })) == &surviving);
    }

    // ---- (12b) a 2D top-level item's geometry is its rectangle in the WORLD: painting, hit testing
    //      and pointer routing all use the same rectangle, whatever its origin ----
    {
        world_t world;
        auto& placed = *new nested_widget_t;
        placed.set_geometry(rect_t{ 30, 20, 60, 40 });
        world.add_item(&placed);
        CHECK(world.item_count() == 1);

        // hit(): an inside world point maps into the item; a point outside the rectangle is a miss.
        CHECK(world.hit(ray_t::from_point(point_t{ 40, 30 })) == &placed);
        CHECK(world.hit(ray_t::from_point(point_t{ 29, 30 })) == nullptr); // left of the rectangle
        CHECK(world.hit(ray_t::from_point(point_t{ 90, 30 })) == nullptr); // right edge is half-open

        // Routing: the session's hit test and the payload mapping follow the same rectangle.
        placed.consume = true;
        CHECK(world.dispatch_input(press_at(point_t{ 40, 30 })));
        CHECK(placed.press_edges == 1);
        CHECK(placed.last_position == point_t{ 10, 10 }); // the world point minus the item origin
        (void)world.dispatch_input(release_at(point_t{ 40, 30 }));
        placed.device_steps = 0;
        CHECK(!world.dispatch_input(press_at(point_t{ 10, 10 }))); // outside: no delivery at all
        CHECK(placed.device_steps == 0);
        (void)world.dispatch_input(release_at(point_t{ 10, 10 }));

        // Painting: the item paints at the rectangle its hit test owns, and nowhere else.
        image_t image{ 120, 100 };
        painter_t painter{ image };
        CHECK(painter.begin());
        painter.clear(color_t::white_color());
        paint_event_t pass{ painter, region_t{ rect_t{ 0, 0, 120, 100 } } };
        world.paint_event(&pass);
        CHECK(image.pixel(30, 20) == nested_widget_t::fill_color);  // top-left corner inside
        CHECK(image.pixel(89, 59) == nested_widget_t::fill_color);  // bottom-right inside corner
        CHECK(image.pixel(29, 20) == color_t::white_color());       // left of the rectangle
        CHECK(image.pixel(90, 20) == color_t::white_color());       // right of the rectangle
        CHECK(image.pixel(30, 60) == color_t::white_color());       // below the rectangle
        CHECK(painter.end());
    }

    // ---- (13) the two input EVENT forms: a borrowed window's adapter dispatches the events to
    //      world_t::event(), which lands them in this session ----
    {
        world_t event_world;
        auto& event_item = *new item_probe_t{ nullptr, rect_t{ 0, 0, 100, 80 } };
        event_world.add_item(&event_item);
        ::hwshqtb::gui::pointer_t pointer;
        pointer.position = point_t{ 10, 10 };
        ::hwshqtb::gui::device_event_t device_step{ pointer };
        CHECK(event_world.event(&device_step));
        CHECK(event_item.steps == 1);
        CHECK(device_step.is_accepted());
        // The plane-less form reaches the focus item, exactly as the raw dispatch_input() path does.
        event_item.set_focus_policy(focus_policy_enum::STRONG_FOCUS);
        event_world.set_focus(&event_item);
        ::hwshqtb::gui::input_t input;
        input.key = interaction_t::space_key;
        input.key_pressed = true;
        ::hwshqtb::gui::input_event_t input_step{ input };
        CHECK(event_world.event(&input_step));
        CHECK(event_item.steps == 2);
        CHECK(input_step.is_accepted());

        // The scroll request reaches world_t::scroll_event(): this world has no window to shift, so the
        // handler drops it (the offscreen contract) and the dispatch still belongs to the world.
        scroll_probe_world_t scroll_world;
        ::hwshqtb::ui::scroll_event_t scroll_request{ rect_t{ 0, 0, 10, 10 }, 0, -4 };
        CHECK(scroll_world.event(&scroll_request));
        CHECK(scroll_world.scroll_events == 1);
        ::hwshqtb::metaobject::event_t not_a_scroll{
            ::hwshqtb::metaobject::event_type_enum::TIMER };
        CHECK(scroll_world.event(&not_a_scroll));
        CHECK(scroll_world.scroll_events == 1); // another type never reaches the scroll handler
    }

    // ---- (14) world_view_t: an item that presents another world inside its own rectangle ----
    //
    // The positive side: the view is a LEAF of the outer tree (hit answers the view itself), a press
    // is mapped into the presented world and delivered there, the presented world paints through the
    // view with the view's rectangle as its window, and the two focus levels (the outer focus on the
    // view item, the inner focus on an inner widget) exist at the same time without affecting each
    // other. The negative side: a point outside the view is not forwarded, a key is not forwarded
    // while the view does not hold the outer focus, and the same device point maps to a different
    // presented-world point after the view's rectangle moved (the mapping follows the CURRENT
    // rectangle, not a position captured earlier).
    {
        // The canonical arrangement: the view IS a top-level item of the outer world (anchored at the
        // world origin), so the outer world forwards the paint pass and the pointer steps to the view
        // UNCHANGED; the view is what clips, translates and maps them.
        world_t inner;
        auto& inner_widget = *new nested_widget_t;
        inner_widget.set_geometry(rect_t{ 0, 0, 300, 200 }); // LARGER than the view: the view clips it
        inner_widget.set_focus_policy(focus_policy_enum::STRONG_FOCUS);
        inner_widget.consume = true;
        inner.add_item(&inner_widget);

        world_t outer;
        auto& view = *new world_view_t{ &inner };
        view.set_focus_policy(focus_policy_enum::STRONG_FOCUS);
        view.set_geometry(rect_t{ 0, 0, 150, 100 });
        outer.add_item(&view);
        CHECK(outer.item_count() == 1);
        CHECK(view.parent() == &outer);
        CHECK(view.world() == &outer);

        // Paint: the world forwards the pass unchanged, so the VIEW's own clip is what keeps the
        // oversized presented content inside 150 x 100.
        image_t image{ 400, 300 };
        painter_t painter{ image };
        CHECK(painter.begin());
        painter.clear(color_t::white_color());
        paint_event_t pass{ painter, region_t{ rect_t{ 0, 0, 400, 300 } } };
        outer.paint_event(&pass);
        CHECK(inner_widget.paints == 1);
        CHECK(image.pixel(0, 0) == nested_widget_t::fill_color);
        CHECK(image.pixel(149, 99) == nested_widget_t::fill_color);
        CHECK(image.pixel(150, 0) == color_t::white_color());   // clipped at the view's right edge
        CHECK(image.pixel(0, 100) == color_t::white_color());   // ... and its bottom edge
        CHECK(image.pixel(299, 199) == color_t::white_color()); // the inner content is 300 x 200
        // The view restores the painter state: the clip it installed while painting the presented
        // world is gone again, so a later painter user is unaffected.
        CHECK(painter.clip_rect() == (rect_t{ 0, 0, 400, 300 }));
        CHECK(painter.end());

        // Input: the outer session maps the world point into the view's coordinates (the view is at
        // the world origin) and the view maps it into the presented world.
        CHECK(outer.focus_item() == nullptr);
        outer.set_focus(&view);
        CHECK(outer.focus_item() == &view);
        CHECK(inner.focus_item() == nullptr);
        CHECK(outer.dispatch_input(press_at(point_t{ 10, 20 })));
        CHECK(inner_widget.device_steps == 1);
        CHECK(inner_widget.press_edges == 1);
        CHECK(inner_widget.last_position == point_t{ 10, 20 });
        CHECK(inner.focus_item() == &inner_widget); // the inner focus moved inside the inner world
        CHECK(outer.focus_item() == &view);          // the outer focus is still the view item
        (void)outer.dispatch_input(release_at(point_t{ 10, 20 }));

        // A point outside the view's rectangle never reaches the presented world.
        const int steps_before = inner_widget.device_steps;
        CHECK(!outer.dispatch_input(press_at(point_t{ 200, 50 })));
        CHECK(inner_widget.device_steps == steps_before);
        CHECK(inner.mouse_target() == nullptr);
        (void)outer.dispatch_input(release_at(point_t{ 200, 50 }));

        // ... and neither does a key while the view does not hold the outer focus.
        outer.set_focus(nullptr);
        interaction_t key;
        key.key = 70;
        key.key_pressed = true;
        CHECK(!outer.dispatch_input(key));
        CHECK(inner_widget.input_steps == 0);
        CHECK(inner_widget.last_key == 0);
    }
    {
        world_t inner;
        auto& inner_widget = *new nested_widget_t;
        inner_widget.set_geometry(rect_t{ 0, 0, 300, 200 }); // LARGER than the view: the view clips it
        inner.add_item(&inner_widget);

        probe_widget_t& outer_root = *new probe_widget_t;
        outer_root.set_geometry(rect_t{ 0, 0, 400, 300 });
        world_t outer;
        outer.add_item(&outer_root);

        auto& view = *new world_view_t{ &inner };
        view.set_focus_policy(focus_policy_enum::STRONG_FOCUS);
        view.set_parent(&outer_root);
        view.set_geometry(rect_t{ 40, 30, 200, 150 });
        CHECK(view.presented_world() == &inner);
        CHECK(view.parent() == &outer_root);
        CHECK(view.world() == &outer);
        CHECK(!view.is_widget()); // an item, not a widget: the outer chain ends at this leaf station
        // The class carries its OWN meta-object: it reports its own name, not the base's.
        CHECK(view.meta_object()->class_name() == "world_view_t");
        CHECK(view.inherits("item2d_t"));
        CHECK(view.meta_object() != &item2d_t::static_meta_object);

        // The presentation pointer is installable and clearable.
        view.set_presented_world(nullptr);
        CHECK(view.presented_world() == nullptr);
        view.set_presented_world(&inner);
        CHECK(view.presented_world() == &inner);

        // The view is a LEAF: the presented world's items are not part of the outer tree, so the outer
        // hit test stops at the view and the outer focus chain never sees the inner widget.
        CHECK(outer.item_count() == 1);
        CHECK(outer.item_at(0) == &outer_root);
        CHECK((view.hit(ray_t::from_point(point_t{ 10, 10 })) == &view));
        CHECK(view.hit(ray_t::from_point(point_t{ -1, 10 })) == nullptr);
        CHECK(view.hit(ray_t::from_point(point_t{ 200, 10 })) == nullptr); // half-open: right edge is out
        CHECK(outer.hit(ray_t::from_point(point_t{ 70, 50 })) == &view);
        CHECK(outer.hit(ray_t::from_point(point_t{ 70, 50 })) != &inner_widget);

        // ---- positive: the presented world paints through the view, clipped to the view rectangle ----
        {
            image_t image{ 400, 300 };
            painter_t painter{ image };
            CHECK(painter.begin());
            painter.clear(color_t::white_color());
            paint_event_t pass{ painter, region_t{ rect_t{ 0, 0, 400, 300 } } };
            outer.paint_event(&pass);
            CHECK(inner_widget.paints == 1); // the view called the presented world's paint entry
            // The presented world's (0, 0) is the view's top-left, so its pixels start at (40, 30).
            CHECK(image.pixel(40, 30) == nested_widget_t::fill_color);
            CHECK(image.pixel(239, 179) == nested_widget_t::fill_color); // bottom-right inside corner
            CHECK(image.pixel(239, 30) == nested_widget_t::fill_color);
            CHECK(image.pixel(40, 179) == nested_widget_t::fill_color);
            // The view is the presented world's window: nothing it paints escapes the rectangle.
            CHECK(image.pixel(39, 30) == color_t::white_color());  // clipped at the left edge
            CHECK(image.pixel(240, 30) == color_t::white_color()); // ... right edge
            CHECK(image.pixel(40, 180) == color_t::white_color()); // ... bottom edge
            CHECK(image.pixel(399, 299) == color_t::white_color()); // nothing outside the outer root
            CHECK(painter.end());
        }
        {
            // A second frame paints again: the view is not a one-shot composition.
            image_t image{ 400, 300 };
            painter_t painter{ image };
            CHECK(painter.begin());
            painter.clear(color_t::white_color());
            paint_event_t pass{ painter, region_t{ rect_t{ 0, 0, 400, 300 } } };
            outer.paint_event(&pass);
            CHECK(inner_widget.paints == 2);
            CHECK(image.pixel(40, 30) == nested_widget_t::fill_color);
            CHECK(painter.end());
        }

        // ---- positive: the OUTER focus is the view item; the inner world's focus is its own ----
        CHECK(outer.focus_item() == nullptr);
        CHECK(inner.focus_item() == nullptr);
        outer.set_focus(&view);
        CHECK(outer.focus_item() == &view);
        CHECK(inner.focus_item() == nullptr); // focusing the view does not reach into the inner world
        outer.set_focus(nullptr);
        view.set_focused(true); // the request side of the same outer focus move
        CHECK(outer.focus_item() == &view);

        // ---- positive: a press inside the view is mapped into the presented world and delivered ----
        inner_widget.set_focus_policy(focus_policy_enum::STRONG_FOCUS);
        inner_widget.consume = true;
        const point_t inner_press_point{ 30, 20 };
        const point_t outer_press_point = point_t{ 40, 30 } + inner_press_point;
        CHECK(outer.dispatch_input(press_at(outer_press_point)));
        CHECK(inner_widget.device_steps == 1);
        CHECK(inner_widget.press_edges == 1);
        CHECK(inner_widget.last_position == inner_press_point); // the payload was mapped into the world
        CHECK(inner_widget.focused());                          // the INNER session focused its widget
        CHECK(inner.focus_item() == &inner_widget);
        CHECK(inner.mouse_target() == &inner_widget); // the INNER session's own grab cursor
        CHECK(outer.focus_item() == &view);           // the OUTER focus is still the view item
        CHECK(outer.mouse_target() == &view);         // the OUTER grab target is the view item
        (void)outer.dispatch_input(release_at(outer_press_point));
        CHECK(inner_widget.release_edges == 1);
        CHECK(inner.mouse_target() == nullptr);
        CHECK(outer.mouse_target() == nullptr);

        // ---- negative: a point outside the view rectangle forwards nothing to the inner world ----
        const int steps_before_outside = inner_widget.device_steps;
        CHECK(!outer.dispatch_input(press_at(point_t{ 10, 10 }))); // inside the outer root, outside the view
        CHECK(inner_widget.device_steps == steps_before_outside);
        CHECK(inner.mouse_target() == nullptr);
        (void)outer.dispatch_input(release_at(point_t{ 10, 10 })); // give the outer grab back
        // The view's own gate, independent of the outer routing: a direct delivery outside rect() is
        // refused, so the step stays unconsumed and the inner world sees no event.
        pointer_t outside_pointer;
        outside_pointer.position = point_t{ 250, 100 }; // right of the 200-wide view
        CHECK(!view.device(outside_pointer));
        CHECK(inner_widget.device_steps == steps_before_outside);
        // An inside direct delivery is forwarded, and the view reports what the inner world consumed.
        pointer_t inside_pointer;
        inside_pointer.position = point_t{ 10, 10 };
        CHECK(view.device(inside_pointer));
        CHECK(inner_widget.device_steps == steps_before_outside + 1);
        CHECK(inner_widget.last_position == point_t{ 10, 10 });

        // ---- positive: a key is forwarded to the inner world only while the VIEW holds the focus ----
        input_t key;
        key.key = 65; // 'A'
        key.key_pressed = true;
        const int inputs_before = inner_widget.input_steps;
        outer.set_focus(nullptr);
        CHECK(!view.input(key)); // no outer focus: the view is not the focus station
        CHECK(inner_widget.input_steps == inputs_before);
        CHECK(inner_widget.last_key == 0);
        outer.set_focus(&view);
        CHECK(view.input(key)); // outer focus on the view: forwarded to the inner focus item
        CHECK(inner_widget.input_steps == inputs_before + 1);
        CHECK(inner_widget.last_key == 65);
        // The same step through the outer session reaches the inner world by the same route.
        interaction_t key_step;
        key_step.key = 66;
        key_step.key_pressed = true;
        CHECK(outer.dispatch_input(key_step));
        CHECK(inner_widget.input_steps == inputs_before + 2);
        CHECK(inner_widget.last_key == 66);
        // Without the outer focus the session has nobody to hand the key to, so nothing reaches the
        // inner world either.
        outer.set_focus(nullptr);
        key_step.key = 67;
        CHECK(!outer.dispatch_input(key_step));
        CHECK(inner_widget.input_steps == inputs_before + 2);
        CHECK(inner_widget.last_key == 66);

        // ---- negative: the same device point maps differently once the view rectangle moved ----
        inner_widget.consume = false; // a move is not consumed; the delivery still happens
        outer.dispatch_input(move_to(point_t{ 90, 80 }));
        CHECK(inner_widget.last_position == point_t{ 50, 50 }); // (90,80) - view origin (40,30)
        view.set_geometry(rect_t{ 60, 50, 200, 150 });
        outer.dispatch_input(move_to(point_t{ 90, 80 }));
        CHECK(inner_widget.last_position == point_t{ 30, 30 }); // same device point, new placement
        // The pixels follow the current rectangle too: the inner (0, 0) is the NEW top-left, and the
        // old place is cleared.
        {
            image_t moved_image{ 400, 300 };
            painter_t moved_painter{ moved_image };
            CHECK(moved_painter.begin());
            moved_painter.clear(color_t::white_color());
            paint_event_t moved_pass{ moved_painter, region_t{ rect_t{ 0, 0, 400, 300 } } };
            outer.paint_event(&moved_pass);
            CHECK(moved_image.pixel(60, 50) == nested_widget_t::fill_color);
            CHECK(moved_image.pixel(259, 199) == nested_widget_t::fill_color);
            CHECK(moved_image.pixel(59, 50) == color_t::white_color());
            CHECK(moved_image.pixel(260, 50) == color_t::white_color());
            CHECK(moved_image.pixel(60, 200) == color_t::white_color());
            CHECK(moved_image.pixel(40, 30) == color_t::white_color()); // the old place is not painted
            CHECK(moved_painter.end());
        }

        // A view that presents nothing paints and forwards nothing (the pointer is cleared through
        // set_presented_world(); the view does not own the world).
        const int paints_before_empty = inner_widget.paints;
        view.set_presented_world(nullptr);
        CHECK(view.presented_world() == nullptr);
        {
            image_t empty_image{ 400, 300 };
            painter_t empty_painter{ empty_image };
            CHECK(empty_painter.begin());
            empty_painter.clear(color_t::white_color());
            paint_event_t empty_pass{ empty_painter, region_t{ rect_t{ 0, 0, 400, 300 } } };
            outer.paint_event(&empty_pass);
            CHECK(inner_widget.paints == paints_before_empty); // nothing is presented, nothing paints
            CHECK(empty_image.pixel(60, 50) == color_t::white_color());
            CHECK(empty_painter.end());
        }
        pointer_t unforwarded_pointer;
        unforwarded_pointer.position = point_t{ 10, 10 };
        CHECK(!view.device(unforwarded_pointer));
        view.set_presented_world(&inner);
        CHECK(view.presented_world() == &inner);
    }
    {
        // The view does not own the presented world: destroying the world only clears this view's
        // pointer (the object-pointer guard), and the view then presents and forwards nothing.
        world_view_t orphan;
        CHECK(orphan.presented_world() == nullptr);
        pointer_t orphan_pointer;
        orphan_pointer.position = point_t{ 1, 1 };
        CHECK(!orphan.device(orphan_pointer)); // no world attached and no world presented
        input_t orphan_key;
        orphan_key.key = 1;
        orphan_key.key_pressed = true;
        CHECK(!orphan.input(orphan_key));

        auto* const doomed_world = new world_t;
        auto* const doomed_item = new nested_widget_t;
        doomed_item->set_geometry(rect_t{ 0, 0, 10, 10 });
        doomed_world->add_item(doomed_item);
        auto& doomed_view = *new world_view_t{ doomed_world };
        CHECK(doomed_view.presented_world() == doomed_world);
        delete doomed_world; // the view does not own it: no destruction of the view follows
        CHECK(doomed_view.presented_world() == nullptr); // the guard turned the pointer null
        CHECK(!doomed_view.device(orphan_pointer));
        CHECK(!doomed_view.input(orphan_key));
        {
            image_t empty_image{ 16, 16 };
            painter_t empty_painter{ empty_image };
            CHECK(empty_painter.begin());
            paint_event_t empty_pass{ empty_painter, region_t{} };
            CHECK(doomed_view.event(&empty_pass)); // nothing to present: paints nothing, does not crash
            CHECK(empty_painter.end());
        }
        delete &doomed_view;
    }

    // -----------------------------------------------------------------------
    // (base world frame request) The tree posts an update_request_event_t to its host; the base
    // world's handler publishes the world's whole client area and asks the window for the frame, and
    // dispatching that request paints it. Without a window the same request is consumed harmlessly
    // (the offscreen contract: the caller paints).
    // -----------------------------------------------------------------------
    {
        offscreen_window_t window{ extent_t{ 100, 60 } };
        world_t host{ window };
        auto* const root = new probe_widget_t;
        root->set_geometry(rect_t{ 0, 0, 100, 60 });
        host.add_item(root);

        CHECK(window.painted_frame_count() == 0);
        root->update();
        ::hwshqtb::metaobject::event_dispatcher_t& dispatcher =
            ::hwshqtb::metaobject::event_dispatcher_t::instance();
        CHECK(dispatcher.has_pending_events(&host));
        dispatcher.send_posted_events(&host, ::hwshqtb::metaobject::event_type_enum::UPDATE_REQUEST);
        CHECK(!window.pending_damage().is_empty()); // the base handler published the whole area
        CHECK(dispatcher.has_pending_events(&window));
        dispatcher.send_posted_events(&window, ::hwshqtb::metaobject::event_type_enum::UPDATE_REQUEST);
        CHECK(window.painted_frame_count() == 1);
        CHECK(window.pending_damage().is_empty());

        world_t bare_host;
        auto* const bare_root = new probe_widget_t;
        bare_host.add_item(bare_root);
        bare_root->update();
        CHECK(dispatcher.has_pending_events(&bare_host));
        dispatcher.send_posted_events(&bare_host, ::hwshqtb::metaobject::event_type_enum::UPDATE_REQUEST);
        CHECK(!dispatcher.has_pending_events(&bare_host)); // consumed, no crash
    }

    if (g_failures == 0) {
        std::printf("world: all %d checks passed\n", g_checks);
        return 0;
    }
    std::printf("world: %d checks, %d failure(s)\n", g_checks, g_failures);
    return 1;
}
