#ifndef HWSHQTB__METAOBJECT__DETAIL__EVENT_ROUND_H
#define HWSHQTB__METAOBJECT__DETAIL__EVENT_ROUND_H

/// @file event_round.h
/// @brief The bounded dispatch-round loop the bounded process_events() entries share (internal, not
///        installed).

#include <chrono>
#include <cstddef>
#include <optional>

#include "hwshqtb/metaobject/event_dispatcher_t.h"

namespace hwshqtb::metaobject::detail {
    /// @brief The deadline a bounded processing call runs to.
    /// @param maximum_time The bound in milliseconds; a non-positive value means "no time left" and
    ///        still runs the one round the loop guarantees.
    /// @return The steady-clock deadline.
    inline std::chrono::steady_clock::time_point deadline_after(int maximum_time) noexcept {
        return std::chrono::steady_clock::now()
            + std::chrono::milliseconds(maximum_time > 0 ? maximum_time : 0);
    }

    /// @brief Run dispatch rounds until @p deadline, then return.
    /// @param deadline The instant to stop at (steady clock).
    /// @param flags Event-processing flags for every round.
    /// @param phase The phase policy to apply, or std::nullopt to run plain rounds.
    /// @note At least one round runs, even when @p deadline has already passed: a bounded call is
    ///       "process for at most this long", and an empty pass is what makes it observably so.
    inline void run_rounds_until(std::chrono::steady_clock::time_point deadline,
                                 process_events_type_t flags,
                                 const std::optional<event_phase_t>& phase) {
        event_dispatcher_t& dispatcher = event_dispatcher_t::instance();
        do {
            if (phase.has_value()) {
                (void)dispatcher.process_phase(flags, *phase);
            }
            else {
                (void)dispatcher.process_events(flags);
            }
        } while (std::chrono::steady_clock::now() < deadline);
    }
}

#endif
