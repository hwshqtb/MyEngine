#ifndef HWSHQTB_TESTS__STEP_DISPATCH_TEST_H
#define HWSHQTB_TESTS__STEP_DISPATCH_TEST_H

/// @file step_dispatch_test.h
/// @brief The test-only adapter that delivers ONE raw window step to a single item the way the input
///        router does: pointer payload -> device_event_t, key/text/wheel -> input_event_t.
///
/// @par Why it lives in the tests
/// Production code never needs this: an item receives the two events from ui::world_t (or
/// ui::im_host_t), which split interaction_t itself. A test that drives a control DIRECTLY starts
/// from the raw interaction_t shape, so this adapter performs the same split and calls the item's
/// device() / input() convenience entries. It is a test fixture, not part of the library.
///
/// @par The wheel step
/// A wheel payload has no position (input_t has none), but the router only ever delivers it to the
/// item the pointer is over: the adapter therefore sends the pointer LEVEL of the step first (a plain
/// move with no edges) and then the wheel, which reproduces the state the router guarantees.

#include "hwshqtb/gui/interaction_t.h"
#include "hwshqtb/ui/item_t.h"

/// @brief Deliver one raw window step to @p item as the input router would.
/// @param item The receiving item.
/// @param in The raw step, in the item's local coordinates.
/// @return true when the item consumed the delivered event.
/// @note A test fixture at global scope on purpose: every test file drives controls with it and the
///       files do not share another header.
inline bool dispatch_step(::hwshqtb::ui::item_t& item,
                          const ::hwshqtb::gui::interaction_t& in) {
    using namespace hwshqtb::gui;
    if (in.key != 0 || !in.text_input.empty()) {
        // The plane-less half: keys and committed text.
        input_t payload;
        payload.key = in.key;
        payload.key_pressed = in.key_pressed;
        payload.key_released = in.key_released;
        payload.text_input = in.text_input;
        payload.modifiers = in.modifiers;
        return item.input(payload);
    }
    if (!(in.wheel == point_t{})) {
        // The pointer level the router's wheel delivery implies, then the wheel itself.
        pointer_t level;
        level.position = in.mouse;
        level.buttons = in.buttons;
        level.modifiers = in.modifiers;
        (void)item.device(level);
        input_t payload;
        payload.wheel = in.wheel;
        payload.modifiers = in.modifiers;
        return item.input(payload);
    }
    // The device-plane half: position, held buttons and the button edges.
    pointer_t payload;
    payload.position = in.mouse;
    payload.buttons = in.buttons;
    payload.button = in.button;
    payload.pressed = in.mouse_pressed;
    payload.released = in.mouse_released;
    payload.modifiers = in.modifiers;
    return item.device(payload);
}

#endif
