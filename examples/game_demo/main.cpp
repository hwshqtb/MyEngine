// W7: game_demo — the minimal frame-driven world.
//
// It proves the smallest useful combination of the ui and gui layers: a ui::world_t attached to a real
// gui::window_t, a repeating timer that advances ONE shared simulation state, and a 2D widget content
// root that paints the current state. The world IS the tree's host and root at once; the window
// adapter below is the only glue, because world_t composes no window and handles no resize.
//
// Event flow, end to end:
//  - window_t paints frame 0 synchronously in show(); its paint_event() hook forwards the pass to
//    world_t::paint_event(), which relays it unchanged to the content root's widget tree.
//  - a platform resize reaches demo_window_t::resize_event(); the adapter fills the content root's
//    geometry with the new client area (world_t has no layout of its own).
//  - one input step reaches demo_window_t::input_step(); the world's own host entry
//    (world_t::dispatch_input()) splits it into the two item events and routes them.
//  - world_t::start_timer(16) makes every tick land in demo_world_t::timer_event(): the world advances
//    the shared state, reports the damaged scene to the window (the host contract:
//    window_t::set_pending_damage() then update()) and closes the window once --duration elapsed.
//
// --duration <ms> closes the window after a bounded time, which is how the demo is verified from a
// script: the loop ends on its own and the process prints the simulated frame count and the wall time
// it took. Without it the window stays open until the user closes it (ESC also closes).

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <string>
#include <string_view>

#include "hwshqtb/gui/color_t.h"
#include "hwshqtb/gui/geometry.h"
#include "hwshqtb/gui/gui_application_t.h"
#include "hwshqtb/gui/painter_t.h"
#include "hwshqtb/gui/region_t.h"
#include "hwshqtb/gui/window_event_t.h"
#include "hwshqtb/gui/window_t.h"
#include "hwshqtb/metaobject/core_application.h"
#include "hwshqtb/metaobject/event_loop_t.h"
#include "hwshqtb/metaobject/event_t.h"
#include "hwshqtb/ui/item2d_t.h"
#include "hwshqtb/ui/ui_event_t.h"
#include "hwshqtb/ui/widget_t.h"
#include "hwshqtb/ui/world_t.h"

using hwshqtb::gui::color_t;
using hwshqtb::gui::extent_t;
using hwshqtb::gui::gui_application_t;
using hwshqtb::gui::interaction_t;
using hwshqtb::gui::painter_t;
using hwshqtb::gui::point_t;
using hwshqtb::gui::rect_t;
using hwshqtb::gui::region_t;
using hwshqtb::gui::resize_event_t;
using hwshqtb::gui::window_t;
using hwshqtb::metaobject::core_application;
using hwshqtb::metaobject::event_loop_t;
using hwshqtb::metaobject::timer_event_t;
using hwshqtb::ui::item2d_t;
using hwshqtb::ui::item_t;
using hwshqtb::ui::paint_event_t;
using hwshqtb::ui::widget_t;
using hwshqtb::ui::world_t;

namespace {
    /// @brief Palette of the demo.
    constexpr color_t background_color{ 18, 28, 40 };  // dark blue-grey
    constexpr color_t square_color{ 255, 214, 10 };    // yellow
    constexpr color_t text_color{ 220, 230, 240 };     // near white

    /// @brief Side of the moving square in pixels.
    constexpr int square_size = 48;

    /// @brief Horizontal speed of the square in device pixels per second.
    constexpr double square_speed = 180.0;

    /// @brief Timer interval of the world in milliseconds (about 62 ticks per second).
    constexpr int frame_interval_ms = 16;

    /// @brief The world state shared between the frame driver and the frame painter.
    struct game_state_t {
        /// @brief Left edge of the moving square in content coordinates.
        double square_x = 0.0;

        /// @brief Horizontal direction of the square: +1 moves right, -1 moves left.
        int direction = 1;

        /// @brief How many timer ticks the world has advanced.
        int frames = 0;

        /// @brief Wall time since the world was constructed, in milliseconds.
        int elapsed_ms = 0;
    };

    /// @brief The content root: paints the shared state (background, moving square, one line of text).
    /// @note It owns no clock and receives no ticks: everything it draws comes from game_state_t, so
    ///       each frame is a pure function of the state the world advances.
    class hud_t final: public widget_t {
    public:
        /// @brief Construct the content root for @p state.
        /// @param state The shared state; it must outlive this widget.
        explicit hud_t(const game_state_t& state):
            widget_t(nullptr),
            _state(&state) { }

    protected:
        void paint_event(paint_event_t* event) override {
            painter_t& painter = event->painter();
            // The dark field keeps the square and the caption readable in every frame.
            painter.set_color(background_color);
            painter.fill_rect(rect());
            // The square: the horizontal position comes from the shared state, the height is centred
            // HERE so a resize needs no second piece of state.
            const int square_y = rect().height() > square_size ? (rect().height() - square_size) / 2 : 0;
            painter.set_color(square_color);
            painter.fill_rect(
                rect_t{ static_cast<int>(_state->square_x), square_y, square_size, square_size });
            // One line built from the state: the values change every tick, so a stale frame is visible
            // both on screen and in a captured image.
            const std::string caption = "game_demo frame " + std::to_string(_state->frames)
                + "  square x=" + std::to_string(static_cast<int>(_state->square_x)) + "  elapsed "
                + std::to_string(_state->elapsed_ms) + " ms";
            painter.set_color(text_color);
            painter.draw_text(point_t{ 12, 24 }, caption);
        }

    private:
        /// @brief The state this content root paints; borrowed, owned by the caller.
        const game_state_t* _state = nullptr;
    };

    /// @brief The frame driver: a world whose timer advances the shared state.
    /// @note It overrides timer_event() only; painting and input keep the ordinary world path.
    class demo_world_t final: public world_t {
    public:
        /// @brief Attach to @p window and drive @p state.
        /// @param window The window this world borrows; it must outlive this world.
        /// @param state The shared state every tick advances; it must outlive this world.
        /// @param duration_ms Close the window after this many milliseconds; 0 runs until the user
        ///        closes it.
        demo_world_t(window_t& window, game_state_t& state, int duration_ms):
            world_t(window),
            _state(&state),
            _duration_ms(duration_ms) {
            // The clock starts at construction, so --duration covers the whole run including startup.
            _start = std::chrono::steady_clock::now();
            _last_tick = _start;
        }

    protected:
        void timer_event(timer_event_t* event) override {
            (void)event; // the world has exactly one timer: every tick is a frame
            const auto now = std::chrono::steady_clock::now();
            const double seconds = std::chrono::duration<double>(now - _last_tick).count();
            _last_tick = now;
            advance(seconds);
            ++_state->frames;
            _state->elapsed_ms = static_cast<int>(
                std::chrono::duration_cast<std::chrono::milliseconds>(now - _start).count());
            window_t* const target = window();
            if (target == nullptr) {
                return; // no window: the caller drives the frame itself (the offscreen contract)
            }
            if (_duration_ms > 0 && _state->elapsed_ms >= _duration_ms) {
                target->close(); // ends the application's loop: the demo has run long enough
                return;
            }
            // The shared state changed: ask for the next frame. A world publishes its whole client
            // area as the damage of every frame it asks for, so this one call is the whole contract.
            notify_repaint();
        }

        /// @brief The client area changed: fill it with the anchored top-level item.
        /// @param event The resize event; event->size() is the new client-area extent.
        /// @note world_t lays out no content, so the top-level item is a plain anchored rectangle the
        ///       caller places; set_geometry() damages the tree too, which schedules the repaint.
        void resize_event(::hwshqtb::gui::resize_event_t* event) override {
            item_t* const top = item_at(0);
            if (top == nullptr || !top->is_item2d()) {
                return;
            }
            static_cast<item2d_t*>(top)->set_geometry(
                ::hwshqtb::gui::rect_t{ ::hwshqtb::gui::point_t{}, event->size() });
        }

    private:
        /// @brief Advance the square by @p seconds and bounce it between the window edges.
        void advance(double seconds) noexcept {
            window_t* const target = window();
            if (target == nullptr || seconds <= 0.0) {
                return;
            }
            const double limit = static_cast<double>(target->size().width() - square_size);
            if (limit <= 0.0) {
                _state->square_x = 0.0;
                return;
            }
            _state->square_x += static_cast<double>(_state->direction) * square_speed * seconds;
            if (_state->square_x < 0.0) {
                _state->square_x = 0.0;
                _state->direction = 1;
            }
            else if (_state->square_x > limit) {
                _state->square_x = limit;
                _state->direction = -1;
            }
        }

        /// @brief The shared state every tick advances; borrowed, owned by the caller.
        game_state_t* _state = nullptr;

        /// @brief Close the window after this many milliseconds; 0 means "run until closed".
        int _duration_ms = 0;

        /// @brief When the world was constructed; --duration is measured from here.
        std::chrono::steady_clock::time_point _start{ };

        /// @brief When the previous tick landed; the frame's delta-time is measured from here.
        std::chrono::steady_clock::time_point _last_tick{ };
    };

    /// @brief The minimal window adapter: forwards the hooks a world cannot reach by itself.
    /// @note Attach the world with set_world() BEFORE show(): show() paints frame 0 synchronously, so
    ///       the paint hook must already have a world to forward to.
    class demo_window_t final: public window_t {
    public:
        demo_window_t():
            window_t("game_demo", extent_t{ 640, 480 }) { }

        /// @brief Attach @p world (nullptr detaches: later hooks do nothing).
        /// @param world The world these hooks forward to; it is borrowed, not owned.
        void set_world(world_t* world) noexcept {
            _world = world;
        }

    protected:
        void paint_event(paint_event_t* event) override {
            if (_world != nullptr) {
                _world->paint_event(event);
            }
        }

        void resize_event(resize_event_t* event) override {
            if (_world == nullptr) {
                return;
            }
            // world_t handles no resize itself: the host dispatches the event into the world, whose
            // resize_event() places the anchored top-level item.
            (void)core_application::send_event(_world, event);
        }

        void input_step(const interaction_t& step) override {
            if (_world == nullptr) {
                return;
            }
            // world_t is the host of its own content root: it splits the raw window step into the
            // item events and routes them synchronously into the tree.
            (void)_world->dispatch_input(step);
        }

    private:
        /// @brief The world this window shows; borrowed, owned by the caller.
        world_t* _world = nullptr;
    };

    /// @brief Parsed command line.
    struct options_t {
        /// @brief Close the window after these milliseconds; 0 keeps it open until the user closes it.
        int duration_ms = 0;
    };

    /// @brief Print the accepted command line.
    void print_usage() {
        std::printf(
            "usage: game_demo [--duration <ms>]\n"
            "  (no arguments)       persistent window; close it or press ESC to exit\n"
            "  --duration <ms>      close the window automatically after <ms> milliseconds\n");
    }

    /// @brief Parse argv; false means the arguments were rejected (the caller exits with 2).
    bool parse_options(int argc, char** argv, options_t& options) {
        for (int i = 1; i < argc; ++i) {
            const std::string_view argument = argv[i];
            if (argument == "--duration") {
                if (i + 1 >= argc) {
                    std::fprintf(stderr, "game_demo: --duration needs a millisecond count\n");
                    return false;
                }
                const std::string value = argv[++i];
                char* end = nullptr;
                const long parsed = std::strtol(value.c_str(), &end, 10);
                if (end == value.c_str() || *end != '\0' || parsed < 0) {
                    std::fprintf(stderr, "game_demo: invalid --duration value '%s'\n", value.c_str());
                    return false;
                }
                options.duration_ms = static_cast<int>(parsed);
            } else if (argument == "--help" || argument == "-h") {
                print_usage();
                std::exit(0);
            } else {
                std::fprintf(stderr, "game_demo: unknown argument '%.*s'\n",
                             static_cast<int>(argument.size()), argument.data());
                return false;
            }
        }
        return true;
    }
}

int main(int argc, char** argv) {
    options_t options;
    if (!parse_options(argc, argv, options)) {
        print_usage();
        return 2;
    }

    try {
        // The application owns the object model and the event loop; the GUI object owns the platform
        // side (video and the native event pump). The platform scope is inner on purpose: every window
        // must be gone before ~gui_application_t stops SDL, and the platform side must be gone before
        // ~core_application.
        core_application application{ argc, argv };
        int exit_code = 0;
        {
            gui_application_t gui;
            const std::string driver{ gui_application_t::video_driver_name() };
            std::printf("[game_demo] video driver: %s\n", driver.empty() ? "(none)" : driver.c_str());

            // Construction order is the ownership order: the window is borrowed by the world, and the
            // world owns the content root as an item child (add_item() takes ownership).
            game_state_t state;
            demo_window_t window;
            demo_world_t world{ window, state, options.duration_ms };
            auto* const hud = new hud_t{ state };
            world.add_item(hud);
            // world_t lays no content out: the caller places the top-level item in window coordinates.
            hud->set_geometry(rect_t{ point_t{}, window.size() });
            world.start_timer(frame_interval_ms);
            // Before show(): show() paints frame 0 synchronously through the adapter's paint hook.
            window.set_world(&world);
            window.show();

            event_loop_t loop;
            exit_code = loop.exec();
            std::printf("[game_demo] simulated %d frame(s) in %d ms; window painted %zu frame(s); "
                        "loop exit %d\n",
                        state.frames, state.elapsed_ms, window.painted_frame_count(), exit_code);
        }
        return exit_code;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "game_demo: %s\n", error.what());
        return 1;
    }
}
