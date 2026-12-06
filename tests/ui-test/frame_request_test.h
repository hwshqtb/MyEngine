#ifndef HWSHQTB_TESTS__FRAME_REQUEST_TEST_H
#define HWSHQTB_TESTS__FRAME_REQUEST_TEST_H

/// @file frame_request_test.h
/// @brief Test helper: dispatch the tree's queued frame requests to its HOST.
///
/// A widget's update() posts an update_request_event_t (QEvent::UpdateRequest) at low priority, so a
/// test that needs the frame must let the host receive its request first. The host is what turns the
/// tree's damage into the window's pending damage, and it paints the frame while handling the
/// request, so the dispatch returns with the pixels current.

#include <cstddef>

#include "hwshqtb/metaobject/event_dispatcher_t.h"
#include "hwshqtb/metaobject/object_t.h"

/// @brief Dispatch every pending update_request_event_t posted to @p host.
/// @param host The tree's request receiver (the world the tree's requests walk up to).
/// @note Only the requests addressed to @p host are dispatched: a frame request the host itself
///       posted to its window stays queued for the test's own frame call.
inline void drain_frame_requests(::hwshqtb::metaobject::object_t& host) {
    ::hwshqtb::metaobject::event_dispatcher_t::instance().send_posted_events(
        &host, ::hwshqtb::metaobject::event_type_enum::UPDATE_REQUEST);
}

#endif
