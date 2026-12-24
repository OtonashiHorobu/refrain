// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/core/event.hpp>

#include <refrain/core/jobs.hpp>
#include <refrain/core/log.hpp>
#include <refrain/platform/process.hpp>

#include <boost/ut.hpp>

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <type_traits>
#include <vector>

namespace dispatch_test {

struct emit_event {
    int value{0};
};

struct decide_event {
    int value{0};
};

struct around_event {
    int value{0};
};

struct pipeline_event {
    int value{0};
};

struct parallel_event {
    int value{0};
};

} // namespace dispatch_test

namespace refrain::contracts {

template <> struct event_traits<dispatch_test::emit_event> {
    static constexpr bool is_event = true;
    static constexpr std::string_view id = "test:emit";
    static constexpr bool batch = false;
    static constexpr bool cancellable = false;
    static constexpr event_dispatch_mode dispatch = event_dispatch_mode::emit;
    static constexpr std::uint32_t dispatch_code = 0;
    static constexpr std::string_view dispatch_name = "emit";
};

template <> struct event_traits<dispatch_test::decide_event> {
    static constexpr bool is_event = true;
    static constexpr std::string_view id = "test:decide";
    static constexpr bool batch = false;
    static constexpr bool cancellable = false;
    static constexpr event_dispatch_mode dispatch = event_dispatch_mode::decide;
    static constexpr std::uint32_t dispatch_code = 1;
    static constexpr std::string_view dispatch_name = "decide";
};

template <> struct event_traits<dispatch_test::around_event> {
    static constexpr bool is_event = true;
    static constexpr std::string_view id = "test:around";
    static constexpr bool batch = false;
    static constexpr bool cancellable = false;
    static constexpr event_dispatch_mode dispatch = event_dispatch_mode::around;
    static constexpr std::uint32_t dispatch_code = 2;
    static constexpr std::string_view dispatch_name = "around";
};

template <> struct event_traits<dispatch_test::pipeline_event> {
    static constexpr bool is_event = true;
    static constexpr std::string_view id = "test:pipeline";
    static constexpr bool batch = false;
    static constexpr bool cancellable = false;
    static constexpr event_dispatch_mode dispatch =
        event_dispatch_mode::pipeline;
    static constexpr std::uint32_t dispatch_code = 3;
    static constexpr std::string_view dispatch_name = "pipeline";
};

template <> struct event_traits<dispatch_test::parallel_event> {
    static constexpr bool is_event = true;
    static constexpr std::string_view id = "test:parallel";
    static constexpr bool batch = false;
    static constexpr bool cancellable = false;
    static constexpr event_dispatch_mode dispatch =
        event_dispatch_mode::parallel;
    static constexpr std::uint32_t dispatch_code = 4;
    static constexpr std::string_view dispatch_name = "parallel";
};

} // namespace refrain::contracts

template <typename Event>
concept can_dispatch_emit =
    requires(const Event &event, refrain::core::events::typed_bus &bus) {
        bus.dispatch_emit(event);
    };
template <typename Event>
concept can_dispatch_decide =
    requires(const Event &event, refrain::core::events::typed_bus &bus) {
        bus.dispatch_decide(event);
    };
template <typename Event>
concept can_dispatch_around =
    requires(Event &event, refrain::core::events::typed_bus &bus) {
        bus.dispatch_around(event);
    };
template <typename Event>
concept can_dispatch_pipeline =
    requires(const Event &event, refrain::core::events::typed_bus &bus) {
        bus.dispatch_pipeline(event);
    };
template <typename Event>
concept can_dispatch_parallel =
    requires(const Event &event, refrain::core::events::typed_bus &bus) {
        bus.dispatch_parallel(event);
    };

static_assert(can_dispatch_emit<dispatch_test::emit_event>);
static_assert(!can_dispatch_decide<dispatch_test::emit_event>);
static_assert(!can_dispatch_parallel<dispatch_test::emit_event>);
static_assert(can_dispatch_decide<dispatch_test::decide_event>);
static_assert(!can_dispatch_emit<dispatch_test::decide_event>);
static_assert(can_dispatch_around<dispatch_test::around_event>);
static_assert(can_dispatch_pipeline<dispatch_test::pipeline_event>);
static_assert(can_dispatch_parallel<dispatch_test::parallel_event>);

namespace {

namespace ev = refrain::core::events;

struct ping {
    int value{};
};

struct pong {
    int value{};
};

struct message {
    std::string text{};
};

// Same unqualified name in two scopes: the canonical type name keeps them
// apart, so the tag must differ even though both are called "event".
namespace alpha {
struct event {
    int value{};
};
} // namespace alpha

namespace beta {
struct event {
    int value{};
};
} // namespace beta

} // namespace

// Registered at static-initialization time; test/main.cpp runs the suites. This
// is Boost.UT's namespace-scope entry point: a `suite` variable initialized
// with a lambda, so the `"name"_test = ...` statements live in a function body.
boost::ut::suite event_suite = [] {
    using namespace boost::ut;

    "event/type_of is a stable compile-time label"_test = [] {
        // The tag is a compile-time hash of the compiler-canonical type name
        // (not the address of a per-type static), so it is identical in every
        // translation unit / dynamic library built from the same declaration
        // rather than being unique to one link image.
        static_assert(ev::type_of<ping>() != 0);
        static_assert(ev::type_of<ping>() == ev::type_of<ping>());
        static_assert(ev::type_of<ping>() != ev::type_of<pong>());
        // Aliases of one type share the tag: the compiler prints the canonical
        // type, so the tag does not depend on how a call site spells the type.
        using ping_alias = ping;
        static_assert(ev::type_of<ping_alias>() == ev::type_of<ping>());
        // Different types that share an unqualified name are still distinct.
        static_assert(ev::type_of<alpha::event>() !=
                      ev::type_of<beta::event>());
        static_assert(ev::type_of<alpha::event>() != ev::type_of<ping>());

        constexpr auto baked_in{ev::type_of<ping>()};
        expect(baked_in == ev::type_of<ping>());
        expect(ev::type_of<ping>() != ev::type_of<pong>());
    };

    "event/bus is neither copyable nor movable"_test = [] {
        // Deferred tasks capture `this`; a copied/moved bus would leave
        // closures pointing at the source object (dangling listeners).
        static_assert(!std::is_copy_constructible_v<ev::bus>);
        static_assert(!std::is_copy_assignable_v<ev::bus>);
        static_assert(!std::is_move_constructible_v<ev::bus>);
        static_assert(!std::is_move_assignable_v<ev::bus>);
        expect(true);
    };

    "event/self-unsubscribe during publish keeps later listeners"_test = [] {
        ev::bus bus{};
        auto order{std::string{}};
        ev::subscription_id first_id{};
        first_id = bus.subscribe<ping>([&bus, &order, &first_id](const ping &) {
            order += 'A';
            // Erasing itself must not shift the vector under the cursor
            // and skip the listener at the next index.
            bus.unsubscribe(first_id);
        });
        (void)bus.subscribe<ping>([&order](const ping &) { order += 'B'; });
        (void)bus.subscribe<ping>([&order](const ping &) { order += 'C'; });

        bus.publish(ping{.value = 0});
        expect(order == "ABC");
        expect(bus.subscribers() == std::size_t{2});
        expect(bus.listener_count(ev::type_of<ping>()) == std::size_t{2});
    };

    "event/unsubscribe of a later listener skips only that listener"_test = [] {
        ev::bus bus{};
        auto order{std::string{}};
        ev::subscription_id second_id{};
        (void)bus.subscribe<ping>([&bus, &order, &second_id](const ping &) {
            order += 'A';
            bus.unsubscribe(second_id); // tombstone B mid-publish
        });
        second_id =
            bus.subscribe<ping>([&order](const ping &) { order += 'B'; });
        (void)bus.subscribe<ping>([&order](const ping &) { order += 'C'; });

        bus.publish(ping{.value = 0});
        expect(order == "AC");
        expect(bus.subscribers() == std::size_t{2});
    };

    "event/unsubscribe of an earlier listener keeps later ones"_test = [] {
        ev::bus bus{};
        auto order{std::string{}};
        ev::subscription_id first_id{};
        first_id =
            bus.subscribe<ping>([&order](const ping &) { order += 'A'; });
        (void)bus.subscribe<ping>([&bus, &order, &first_id](const ping &) {
            order += 'B';
            bus.unsubscribe(first_id); // erase before the cursor
        });
        (void)bus.subscribe<ping>([&order](const ping &) { order += 'C'; });

        bus.publish(ping{.value = 0});
        expect(order == "ABC");
        expect(bus.subscribers() == std::size_t{2});
    };

    "event/subscribe during publish does not receive the in-flight event"_test =
        [] {
            ev::bus bus{};
            auto order{std::string{}};
            auto added{false};
            (void)bus.subscribe<ping>([&bus, &order, &added](const ping &) {
                order += 'A';
                if (!added) {
                    added = true;
                    (void)bus.subscribe<ping>(
                        [&order](const ping &) { order += 'D'; });
                }
            });

            bus.publish(ping{.value = 0});
            expect(order == "A");
            expect(added);
            expect(bus.subscribers() == std::size_t{2});

            // The next publish does reach the listener added by the callback,
            // in registration order: both listeners use the default priority,
            // so the appended listener sorts after the existing one.
            order.clear();
            bus.publish(ping{.value = 1});
            expect(order == "AD");
            expect(order.size() == std::size_t{2});
        };

    // A listener subscribed during a publish is appended so the running
    // iteration is not shifted; the outermost publish must restore dispatch
    // order before it returns, otherwise a higher-priority listener added from
    // inside a callback stays behind the lower-priority listeners forever.
    "event/subscribe during publish restores priority order"_test = [] {
        ev::bus bus{};
        auto order{std::string{}};
        auto added{false};
        (void)bus.subscribe<ping>([&bus, &order, &added](const ping &) {
            order += 'A';
            if (!added) {
                added = true;
                (void)bus.subscribe<ping>(
                    ev::event_priority::high,
                    [&order](const ping &) { order += 'H'; });
            }
        });
        (void)bus.subscribe<ping>(ev::event_priority::low,
                                  [&order](const ping &) { order += 'L'; });

        // The in-flight publish is unaffected: the new listener does not
        // receive the event and the registered listeners keep their order.
        bus.publish(ping{.value = 0});
        expect(order == "AL");

        // The next publish runs the high-priority listener first.
        order.clear();
        bus.publish(ping{.value = 1});
        expect(order == "HAL");

        // No further subscription happens: the restored order stays stable.
        order.clear();
        bus.publish(ping{.value = 2});
        expect(order == "HAL");
    };

    "event/clear from a listener is safe and stops delivery"_test = [] {
        ev::bus bus{};
        auto calls{std::size_t{}};
        (void)bus.subscribe<ping>([&bus, &calls](const ping &) {
            ++calls;
            bus.clear();
        });
        (void)bus.subscribe<ping>([&calls](const ping &) { ++calls; });
        (void)bus.subscribe<ping>([&calls](const ping &) { ++calls; });

        bus.publish(ping{.value = 0});
        expect(calls == std::size_t{1});
        expect(bus.subscribers() == std::size_t{0});
        expect(bus.pending() == std::size_t{0});
    };

    "event/a throwing listener does not skip the ones behind it"_test = [] {
        ev::bus bus{};
        auto before{std::size_t{}};
        auto after{std::size_t{}};
        (void)bus.subscribe<ping>([&before](const ping &) { ++before; });
        (void)bus.subscribe<ping>([](const ping &) { throw 7; });
        (void)bus.subscribe<ping>([&after](const ping &) { ++after; });

        bool caught{false};
        try {
            bus.publish(ping{.value = 1});
        } catch (const int &) {
            caught = true;
        }
        // The exception still reaches the caller, and every listener ran.
        expect(caught);
        expect(before == std::size_t{1});
        expect(after == std::size_t{1});
        bus.clear();
    };

    "event/multiple throwing listeners report one bounded summary"_test = [] {
        namespace fs = std::filesystem;
        refrain::log::shutdown();
        const auto directory{
            fs::temp_directory_path() /
            ("refrain-event-" +
             std::to_string(refrain::platform::process_id()) + "-" +
             std::to_string(
                 std::chrono::steady_clock::now().time_since_epoch().count()))};
        fs::create_directories(directory);
        const auto log_path{directory / "event.log"};
        refrain::log::config cfg{};
        cfg.console_level = refrain::log::level::off;
        cfg.file_path = log_path.string();
        cfg.file_level = refrain::log::level::error;
        expect(static_cast<bool>(refrain::log::init(cfg)));

        ev::bus bus{};
        std::size_t survivors{0};
        (void)bus.subscribe<ping>([](const ping &) { throw 7; });
        (void)bus.subscribe<ping>([](const ping &) { throw 9; });
        (void)bus.subscribe<ping>([&survivors](const ping &) { ++survivors; });
        bool caught{false};
        try {
            bus.publish(ping{.value = 1});
        } catch (const int &) {
            caught = true;
        }
        refrain::log::shutdown();

        expect(caught);
        expect(survivors == std::size_t{1});
        std::ifstream input{log_path};
        std::ostringstream buffer;
        buffer << input.rdbuf();
        const auto text{buffer.str()};
        input.close();
        expect(text.find(" had 2 failing listeners") != std::string::npos)
            << text;
        fs::remove_all(directory);
    };

    "event/removals are purged after a throwing listener"_test = [] {
        ev::bus bus{};
        auto removed_calls{std::size_t{}};
        ev::subscription_id victim{};
        // The throwing listener runs first and tombstones the listener that
        // follows it; the pending exception must still reset the publish depth
        // and purge the tombstone.
        (void)bus.subscribe<ping>([&bus, &victim](const ping &) {
            bus.unsubscribe(victim);
            throw 42;
        });
        victim = bus.subscribe<ping>(
            [&removed_calls](const ping &) { ++removed_calls; });

        bool caught{false};
        try {
            bus.publish(ping{.value = 0});
        } catch (const int &) {
            caught = true;
        }
        expect(caught);
        // The publish depth was reset and the tombstone purged, so the bus is
        // usable again and the removed listener was never invoked.
        expect(bus.subscribers() == std::size_t{1});
        expect(removed_calls == std::size_t{0});

        bus.clear();
        expect(bus.subscribers() == std::size_t{0});
        auto calls{std::size_t{}};
        (void)bus.subscribe<ping>([&calls](const ping &) { ++calls; });
        bus.publish(ping{.value = 1});
        expect(calls == std::size_t{1});
    };

    "event/subscribe returns unique increasing ids"_test = [] {
        ev::bus bus{};
        const auto first{bus.subscribe<ping>([](const ping &) {})};
        const auto second{bus.subscribe<ping>([](const ping &) {})};
        expect(first != second);
        expect(second > first);
        expect(bus.subscribers() == std::size_t{2});
    };

    "event/publish invokes listeners in subscription order"_test = [] {
        ev::bus bus{};
        auto order{std::string{}};
        (void)bus.subscribe<ping>([&order](const ping &event) {
            order += static_cast<char>('1' + event.value);
        });
        (void)bus.subscribe<ping>([&order](const ping &event) {
            order += static_cast<char>('a' + event.value);
        });
        (void)bus.subscribe<ping>([&order](const ping &event) {
            order += static_cast<char>('A' + event.value);
        });
        bus.publish(ping{.value = 0});
        expect(order == "1aA");
    };

    "event/different types do not interfere"_test = [] {
        ev::bus bus{};
        auto pings{std::size_t{}};
        auto pongs{std::size_t{}};
        (void)bus.subscribe<ping>([&pings](const ping &) { ++pings; });
        (void)bus.subscribe<pong>([&pongs](const pong &) { ++pongs; });

        bus.publish(ping{.value = 1});
        expect(pings == std::size_t{1});
        expect(pongs == std::size_t{0});

        bus.publish(pong{.value = 2});
        expect(pings == std::size_t{1});
        expect(pongs == std::size_t{1});

        expect(bus.listener_count(ev::type_of<ping>()) == std::size_t{1});
        expect(bus.listener_count(ev::type_of<pong>()) == std::size_t{1});
        expect(bus.listener_count(ev::type_of<message>()) == std::size_t{0});
        expect(bus.subscribers() == std::size_t{2});
    };

    "event/unsubscribe removes one listener and ignores unknown ids"_test = [] {
        ev::bus bus{};
        auto pings{std::size_t{}};
        const auto kept{
            bus.subscribe<ping>([&pings](const ping &) { ++pings; })};
        const auto removed{
            bus.subscribe<ping>([&pings](const ping &) { pings += 10; })};

        bus.unsubscribe(removed);
        expect(bus.subscribers() == std::size_t{1});
        bus.publish(ping{.value = 0});
        expect(pings == std::size_t{1});

        bus.unsubscribe(removed);         // already removed: no-op
        bus.unsubscribe(removed + 1000U); // never subscribed: no-op
        expect(bus.subscribers() == std::size_t{1});
        expect(bus.listener_count(ev::type_of<ping>()) == std::size_t{1});

        bus.unsubscribe(kept);
        expect(bus.subscribers() == std::size_t{0});
        expect(bus.listener_count(ev::type_of<ping>()) == std::size_t{0});
    };

    "event/post defers delivery until dispatch"_test = [] {
        ev::bus bus{};
        auto calls{std::size_t{}};
        (void)bus.subscribe<ping>([&calls](const ping &) { ++calls; });

        bus.post(ping{.value = 7});
        expect(calls == std::size_t{0});
        expect(bus.pending() == std::size_t{1});

        expect(bus.dispatch() == std::size_t{1});
        expect(calls == std::size_t{1});
        expect(bus.pending() == std::size_t{0});
        expect(bus.dispatch() == std::size_t{0});
    };

    "event/dispatch drains in post order"_test = [] {
        ev::bus bus{};
        auto order{std::string{}};
        (void)bus.subscribe<ping>([&order](const ping &event) {
            order += static_cast<char>('0' + event.value);
        });

        bus.post(ping{.value = 1});
        bus.post(ping{.value = 2});
        bus.post(ping{.value = 3});
        expect(bus.pending() == std::size_t{3});

        expect(bus.dispatch() == std::size_t{3});
        expect(order == "123");
        expect(bus.pending() == std::size_t{0});
    };

    "event/post from a listener is dispatched in the same call"_test = [] {
        ev::bus bus{};
        auto order{std::string{}};
        (void)bus.subscribe<ping>([&bus, &order](const ping &event) {
            order += static_cast<char>('0' + event.value);
            if (event.value == 1) {
                bus.post(ping{.value = 2});
            }
        });

        bus.post(ping{.value = 1});
        expect(bus.dispatch() == std::size_t{2});
        expect(order == "12");
        expect(bus.pending() == std::size_t{0});
    };

    "event/post from a listener keeps FIFO order"_test = [] {
        ev::bus bus{};
        auto order{std::string{}};
        (void)bus.subscribe<ping>([&bus, &order](const ping &event) {
            order += static_cast<char>('0' + event.value);
            if (event.value == 1) {
                bus.post(ping{.value = 9});
            }
        });

        bus.post(ping{.value = 1});
        bus.post(ping{.value = 3});
        expect(bus.dispatch() == std::size_t{3});
        expect(order == "139");
    };

    // A listener that re-posts the same event must not keep dispatch() running
    // forever: one call publishes at most `max_events_per_dispatch` events and
    // leaves the rest queued for the following call.
    "event/dispatch respects the per-call event budget"_test = [] {
        ev::bus bus{};
        auto calls{std::size_t{}};
        (void)bus.subscribe<ping>([&bus, &calls](const ping &event) {
            ++calls;
            bus.post(ping{.value = event.value + 1});
        });
        bus.set_max_events_per_dispatch(3);
        bus.post(ping{.value = 0});

        expect(bus.dispatch() == std::size_t{3});
        expect(calls == std::size_t{3});
        expect(bus.pending() > std::size_t{0});

        // The remainder is drained by the next call, not dropped.
        expect(bus.dispatch() == std::size_t{3});
        expect(calls == std::size_t{6});

        // 0 means unlimited.
        bus.clear(); // removes the self-posting listener, drops pending events
        expect(bus.pending() == std::size_t{0});
        bus.set_max_events_per_dispatch(0);
        for (int value = 0; value < 5; ++value) {
            bus.post(ping{.value = value});
        }
        expect(bus.dispatch() == std::size_t{5});
        expect(bus.pending() == std::size_t{0});
    };

    "event/post stores the event by value"_test = [] {
        ev::bus bus{};
        auto seen{std::string{}};
        (void)bus.subscribe<message>(
            [&seen](const message &event) { seen = event.text; });

        {
            auto outgoing{message{}};
            outgoing.text = "hello";
            bus.post(outgoing);
        } // outgoing is destroyed here: the queued copy must stay valid

        expect(bus.dispatch() == std::size_t{1});
        expect(seen == "hello");
    };

    "event/clear drops listeners and pending events"_test = [] {
        ev::bus bus{};
        auto calls{std::size_t{}};
        (void)bus.subscribe<ping>([&calls](const ping &) { ++calls; });
        bus.post(ping{.value = 1});

        bus.clear();
        expect(bus.subscribers() == std::size_t{0});
        expect(bus.pending() == std::size_t{0});
        expect(bus.dispatch() == std::size_t{0});

        bus.publish(ping{.value = 2});
        expect(calls == std::size_t{0});
        expect(bus.listener_count(ev::type_of<ping>()) == std::size_t{0});
    };

    "event/raw subscribe takes an untyped listener"_test = [] {
        ev::bus bus{};
        auto seen{0};
        const auto id{
            bus.subscribe(ev::type_of<ping>(), [&seen](const void *payload) {
                seen = static_cast<const ping *>(payload)->value;
            })};
        expect(id != ev::subscription_id{0});
        expect(bus.listener_count(ev::type_of<ping>()) == std::size_t{1});

        bus.publish(ping{.value = 42});
        expect(seen == 42);

        bus.unsubscribe(id);
        expect(bus.subscribers() == std::size_t{0});
    };

    "event/priority orders high before normal before low"_test = [] {
        ev::bus bus{};
        std::vector<int> seen{};
        (void)bus.subscribe<ping>(ev::event_priority::low,
                                  [&seen](const ping &) { seen.push_back(1); });
        (void)bus.subscribe<ping>(ev::event_priority::high,
                                  [&seen](const ping &) { seen.push_back(2); });
        (void)bus.subscribe<ping>(ev::event_priority::normal,
                                  [&seen](const ping &) { seen.push_back(3); });
        (void)bus.subscribe<ping>(ev::event_priority::high,
                                  [&seen](const ping &) { seen.push_back(4); });

        bus.publish(ping{.value = 7});
        expect(seen == std::vector<int>{2, 4, 3, 1});
    };

    // Typed dispatch: the compile-time trait selects one dispatcher, and the
    // other mode methods are removed from overload resolution.
    "event/typed dispatch mode is enforced at compile time"_test = [] {
        // The namespace-scope concept assertions above prove that only the
        // declared mode's dispatcher participates in overload resolution.
        ev::typed_bus bus{};
        expect(bus.subscribers() == std::size_t{0});
        expect(true);
    };

    "event/typed emit orders by priority and registration key and aggregates failures"_test =
        [] {
            ev::typed_bus bus{};
            std::vector<std::string> order{};
            const auto add = [&](std::string label, ev::event_priority priority,
                                 std::string submod, std::size_t index) {
                (void)bus.subscribe<dispatch_test::emit_event>(
                    [&order, label = std::move(label)](
                        const dispatch_test::emit_event &) {
                        order.push_back(label);
                        return refrain::status_ok();
                    },
                    priority, submod, index);
            };
            // Deliberately scrambled registration order.
            add("b1", ev::event_priority::normal, "b", 1);
            add("a2", ev::event_priority::normal, "a", 2);
            add("high", ev::event_priority::high, "z", 0);
            add("a1", ev::event_priority::normal, "a", 1);
            add("b0", ev::event_priority::low, "a", 0);
            const auto outcome{
                bus.dispatch_emit(dispatch_test::emit_event{.value = 1})};
            expect(outcome.has_value());
            expect(order ==
                   (std::vector<std::string>{"high", "a1", "a2", "b1", "b0"}));

            bus.clear();
            order.clear();
            (void)bus.subscribe<dispatch_test::emit_event>(
                [&order](const dispatch_test::emit_event &) {
                    order.push_back("first");
                    return std::unexpected{refrain::make_error(
                        refrain::error_code::permission_denied, "first")};
                },
                ev::event_priority::normal, "a", 0);
            (void)bus.subscribe<dispatch_test::emit_event>(
                [&order](const dispatch_test::emit_event &) {
                    order.push_back("second");
                    return std::unexpected{refrain::make_error(
                        refrain::error_code::io_error, "second")};
                },
                ev::event_priority::normal, "a", 1);
            (void)bus.subscribe<dispatch_test::emit_event>(
                [&order](const dispatch_test::emit_event &) {
                    order.push_back("third");
                    return refrain::status_ok();
                },
                ev::event_priority::normal, "a", 2);
            const auto failed{
                bus.dispatch_emit(dispatch_test::emit_event{.value = 2})};
            expect(!failed.has_value());
            expect(failed.error().code ==
                   refrain::error_code::permission_denied);
            expect(failed.error().message == "first; second");
            expect(order ==
                   (std::vector<std::string>{"first", "second", "third"}));
        };

    "event/typed emit contains listener exceptions and keeps later listeners"_test =
        [] {
            ev::typed_bus bus{};
            auto before{std::size_t{}};
            auto after{std::size_t{}};
            (void)bus.subscribe<dispatch_test::emit_event>(
                [&before](const dispatch_test::emit_event &) {
                    ++before;
                    return refrain::status_ok();
                });
            (void)bus.subscribe<dispatch_test::emit_event>(
                [](const dispatch_test::emit_event &) -> refrain::status {
                    throw std::runtime_error{"listener failure"};
                });
            (void)bus.subscribe<dispatch_test::emit_event>(
                [&after](const dispatch_test::emit_event &) {
                    ++after;
                    return refrain::status_ok();
                });
            const auto outcome{
                bus.dispatch_emit(dispatch_test::emit_event{.value = 0})};
            expect(!outcome.has_value());
            expect(outcome.error().code == refrain::error_code::unknown);
            expect(before == std::size_t{1});
            expect(after == std::size_t{1});
        };

    "event/typed decide stops on the first non-empty decision"_test = [] {
        ev::typed_bus bus{};
        std::vector<std::string> order{};
        (void)bus.subscribe<dispatch_test::decide_event>(
            [&order](const dispatch_test::decide_event &)
                -> refrain::result<refrain::contracts::event_decision> {
                order.push_back("pass");
                return refrain::contracts::event_decision{.decided = false};
            },
            ev::event_priority::high, "a", 0);
        (void)bus.subscribe<dispatch_test::decide_event>(
            [&order](const dispatch_test::decide_event &)
                -> refrain::result<refrain::contracts::event_decision> {
                order.push_back("deny");
                return refrain::contracts::event_decision{
                    .decided = true,
                    .outcome = std::unexpected{refrain::make_error(
                        refrain::error_code::permission_denied, "denied")}};
            },
            ev::event_priority::normal, "a", 1);
        (void)bus.subscribe<dispatch_test::decide_event>(
            [&order](const dispatch_test::decide_event &)
                -> refrain::result<refrain::contracts::event_decision> {
                order.push_back("never");
                return refrain::contracts::event_decision{
                    .decided = true, .outcome = refrain::status_ok()};
            },
            ev::event_priority::low, "a", 2);
        const auto decision{
            bus.dispatch_decide(dispatch_test::decide_event{.value = 1})};
        expect(decision.has_value());
        if (decision) {
            expect(decision->decided);
            expect(!decision->outcome.has_value());
            expect(decision->outcome.error().code ==
                   refrain::error_code::permission_denied);
        }
        expect(order == (std::vector<std::string>{"pass", "deny"}));

        // No listener decides: the result is an empty decision.
        ev::typed_bus empty{};
        (void)empty.subscribe<dispatch_test::decide_event>(
            [](const dispatch_test::decide_event &) {
                return refrain::contracts::event_decision{.decided = false};
            });
        const auto undecided{
            empty.dispatch_decide(dispatch_test::decide_event{.value = 0})};
        expect(undecided.has_value());
        if (undecided) {
            expect(!undecided->decided);
            expect(undecided->outcome.has_value());
        }

        // A failed listener fails the dispatch closed and stops the chain.
        ev::typed_bus failing{};
        auto later{false};
        (void)failing.subscribe<dispatch_test::decide_event>(
            [](const dispatch_test::decide_event &)
                -> refrain::result<refrain::contracts::event_decision> {
                return std::unexpected{refrain::make_error(
                    refrain::error_code::io_error, "policy failed")};
            },
            ev::event_priority::normal, "a", 0);
        (void)failing.subscribe<dispatch_test::decide_event>(
            [&later](const dispatch_test::decide_event &) {
                later = true;
                return refrain::contracts::event_decision{.decided = true};
            },
            ev::event_priority::normal, "a", 1);
        const auto failed{
            failing.dispatch_decide(dispatch_test::decide_event{.value = 1})};
        expect(!failed.has_value());
        expect(!later);
    };

    "event/typed around wraps next, short-circuits and caps depth"_test = [] {
        ev::typed_bus bus{};
        std::vector<std::string> order{};
        (void)bus.subscribe<dispatch_test::around_event>(
            [&order](dispatch_test::around_event &event,
                     ev::typed_bus::next_fn next) -> refrain::status {
                order.push_back("outer-before");
                event.value += 1;
                auto inner{next()};
                order.push_back("outer-after");
                return inner;
            },
            ev::event_priority::high, "b", 0);
        (void)bus.subscribe<dispatch_test::around_event>(
            [&order](dispatch_test::around_event &event,
                     ev::typed_bus::next_fn next) -> refrain::status {
                order.push_back("inner-before");
                event.value *= 2;
                auto result{next()};
                order.push_back("inner-after");
                return result;
            },
            ev::event_priority::normal, "a", 0);
        dispatch_test::around_event request{.value = 3};
        auto terminal_calls{0};
        const auto result{
            bus.dispatch_around(request, [&]() -> refrain::status {
                ++terminal_calls;
                order.push_back("terminal");
                return refrain::status_ok();
            })};
        expect(result.has_value());
        expect(order == (std::vector<std::string>{
                            "outer-before", "inner-before", "terminal",
                            "inner-after", "outer-after"}));
        expect(request.value == 8);
        expect(terminal_calls == 1);

        // Not calling next short-circuits the rest of the chain and terminal.
        ev::typed_bus short_bus{};
        order.clear();
        (void)short_bus.subscribe<dispatch_test::around_event>(
            [&order](dispatch_test::around_event &event,
                     ev::typed_bus::next_fn) -> refrain::status {
                order.push_back("short");
                event.value = 42;
                return std::unexpected{refrain::make_error(
                    refrain::error_code::permission_denied, "stopped")};
            },
            ev::event_priority::high, "a", 0);
        (void)short_bus.subscribe<dispatch_test::around_event>(
            [&order](dispatch_test::around_event &,
                     ev::typed_bus::next_fn next) -> refrain::status {
                order.push_back("never");
                return next();
            });
        dispatch_test::around_event short_request{.value = 1};
        auto short_terminal{false};
        const auto stopped{
            short_bus.dispatch_around(short_request, [&]() -> refrain::status {
                short_terminal = true;
                return refrain::status_ok();
            })};
        expect(!stopped.has_value());
        expect(stopped.error().code == refrain::error_code::permission_denied);
        expect(order == (std::vector<std::string>{"short"}));
        expect(!short_terminal);
        expect(short_request.value == 42);

        // Default depth cap is 16; a lowered cap rejects a longer chain.
        ev::typed_bus capped{};
        capped.set_max_around_depth(2);
        for (int index = 0; index < 3; ++index) {
            (void)capped.subscribe<dispatch_test::around_event>(
                [](dispatch_test::around_event &event,
                   ev::typed_bus::next_fn next) -> refrain::status {
                    event.value += 1;
                    return next();
                },
                ev::event_priority::normal, "a",
                static_cast<std::size_t>(index));
        }
        dispatch_test::around_event capped_request{.value = 0};
        ev::typed_bus empty_bus{};
        const auto empty_result{empty_bus.dispatch_around(capped_request)};
        expect(empty_result.has_value());
        auto rejected{capped.dispatch_around(
            capped_request, [] { return refrain::status_ok(); })};
        expect(!rejected.has_value());
        expect(rejected.error().code == refrain::error_code::unsupported);

        // The default cap is exactly 16: a 16-listener chain succeeds and a
        // 17-listener chain is rejected before any handler runs.
        ev::typed_bus default_depth{};
        for (int index = 0; index < 16; ++index) {
            (void)default_depth.subscribe<dispatch_test::around_event>(
                [](dispatch_test::around_event &event,
                   ev::typed_bus::next_fn next) -> refrain::status {
                    event.value += 1;
                    return next();
                },
                ev::event_priority::normal, "a",
                static_cast<std::size_t>(index));
        }
        dispatch_test::around_event depth_request{.value = 0};
        expect(default_depth.dispatch_around(depth_request).has_value());
        expect(depth_request.value == 16);
        (void)default_depth.subscribe<dispatch_test::around_event>(
            [](dispatch_test::around_event &event,
               ev::typed_bus::next_fn next) -> refrain::status {
                event.value += 1;
                return next();
            },
            ev::event_priority::normal, "a", 16);
        const auto too_deep{default_depth.dispatch_around(depth_request)};
        expect(!too_deep.has_value());
        expect(too_deep.error().code == refrain::error_code::unsupported);
        expect(depth_request.value == 16);

        // The continuation is forwarded as an rvalue to handlers that take it
        // by value or rvalue reference.
        ev::typed_bus rvalue_bus{};
        (void)rvalue_bus.subscribe<dispatch_test::around_event>(
            [](dispatch_test::around_event &event,
               ev::typed_bus::next_fn &&next) -> refrain::status {
                event.value += 7;
                return next();
            },
            ev::event_priority::normal, "a", 0);
        dispatch_test::around_event rvalue_request{.value = 1};
        expect(rvalue_bus.dispatch_around(rvalue_request).has_value());
        expect(rvalue_request.value == 8);
    };

    "event/typed pipeline threads values and returns the final one"_test = [] {
        ev::typed_bus bus{};
        std::vector<std::string> order{};
        const auto add = [&](std::string label, int delta,
                             ev::event_priority priority, std::size_t index) {
            (void)bus.subscribe<dispatch_test::pipeline_event>(
                [&order, label = std::move(label),
                 delta](const dispatch_test::pipeline_event &value)
                    -> refrain::result<dispatch_test::pipeline_event> {
                    order.push_back(label);
                    dispatch_test::pipeline_event next{value};
                    next.value += delta;
                    return next;
                },
                priority, "pipeline", index);
        };
        add("second", 20, ev::event_priority::normal, 1);
        add("first", 1, ev::event_priority::normal, 0);
        add("high", 100, ev::event_priority::high, 0);
        const auto result{
            bus.dispatch_pipeline(dispatch_test::pipeline_event{.value = 2})};
        expect(result.has_value());
        if (result) {
            expect(result->value == 123);
        }
        expect(order == (std::vector<std::string>{"high", "first", "second"}));

        ev::typed_bus failing{};
        auto after{false};
        (void)failing.subscribe<dispatch_test::pipeline_event>(
            [](const dispatch_test::pipeline_event &)
                -> refrain::result<dispatch_test::pipeline_event> {
                return std::unexpected{refrain::make_error(
                    refrain::error_code::invalid_argument, "bad value")};
            });
        (void)failing.subscribe<dispatch_test::pipeline_event>(
            [&after](const dispatch_test::pipeline_event &value)
                -> refrain::result<dispatch_test::pipeline_event> {
                after = true;
                return value;
            },
            ev::event_priority::low, "a", 1);
        const auto failed{failing.dispatch_pipeline(
            dispatch_test::pipeline_event{.value = 0})};
        expect(!failed.has_value());
        expect(failed.error().code == refrain::error_code::invalid_argument);
        expect(!after);
    };

    "event/typed parallel runs on the job pool and merges deterministically"_test =
        [] {
            refrain::core::jobs::executor pool{2};
            ev::typed_bus bus{};
            bus.set_job_executor(&pool);
            const auto caller{std::this_thread::get_id()};
            std::atomic<int> workers{0};
            (void)bus.subscribe<dispatch_test::parallel_event>(
                [&](const dispatch_test::parallel_event &) {
                    if (std::this_thread::get_id() != caller) {
                        workers.fetch_add(1, std::memory_order_relaxed);
                    }
                    std::this_thread::sleep_for(std::chrono::milliseconds{15});
                    return std::unexpected{refrain::make_error(
                        refrain::error_code::io_error, "first")};
                },
                ev::event_priority::high, "a", 0);
            (void)bus.subscribe<dispatch_test::parallel_event>(
                [&](const dispatch_test::parallel_event &) {
                    std::this_thread::sleep_for(std::chrono::milliseconds{5});
                    return std::unexpected{refrain::make_error(
                        refrain::error_code::permission_denied, "second")};
                },
                ev::event_priority::normal, "a", 1);
            (void)bus.subscribe<dispatch_test::parallel_event>(
                [&](const dispatch_test::parallel_event &) {
                    std::this_thread::sleep_for(std::chrono::milliseconds{10});
                    return std::unexpected{refrain::make_error(
                        refrain::error_code::invalid_argument, "third")};
                },
                ev::event_priority::low, "a", 2);
            const auto outcome{bus.dispatch_parallel(
                dispatch_test::parallel_event{.value = 1})};
            expect(!outcome.has_value());
            // The first listener keeps its error code and every later message
            // is appended in listener order, never completion order.
            expect(outcome.error().code == refrain::error_code::io_error);
            expect(outcome.error().message == "first; second; third");
            expect(workers.load(std::memory_order_relaxed) > 0);
        };

    "event/typed mutation during dispatch affects the next dispatch only"_test =
        [] {
            ev::typed_bus bus{};
            std::vector<std::string> order{};
            ev::subscription_id victim{0};
            auto added{false};
            (void)bus.subscribe<dispatch_test::emit_event>(
                [&](const dispatch_test::emit_event &) {
                    order.push_back("A");
                    bus.unsubscribe(victim);
                    if (!added) {
                        added = true;
                        (void)bus.subscribe<dispatch_test::emit_event>(
                            [&order](const dispatch_test::emit_event &) {
                                order.push_back("C");
                                return refrain::status_ok();
                            },
                            ev::event_priority::normal, "b", 0);
                    }
                    return refrain::status_ok();
                },
                ev::event_priority::normal, "a", 0);
            victim = bus.subscribe<dispatch_test::emit_event>(
                [&order](const dispatch_test::emit_event &) {
                    order.push_back("B");
                    return refrain::status_ok();
                },
                ev::event_priority::normal, "a", 1);
            expect(bus.dispatch_emit(dispatch_test::emit_event{}).has_value());
            expect(order == (std::vector<std::string>{"A"}));
            order.clear();
            expect(bus.dispatch_emit(dispatch_test::emit_event{}).has_value());
            expect(order == (std::vector<std::string>{"A", "C"}));
            expect(bus.subscribers() == std::size_t{2});
        };

    "event/typed listener budget rejects an oversized dispatch"_test = [] {
        ev::typed_bus bus{};
        bus.set_max_listeners_per_dispatch(2);
        auto called{0};
        for (std::size_t index = 0; index < 3; ++index) {
            (void)bus.subscribe<dispatch_test::emit_event>(
                [&called](const dispatch_test::emit_event &) {
                    ++called;
                    return refrain::status_ok();
                },
                ev::event_priority::normal, "a", index);
        }
        const auto outcome{bus.dispatch_emit(dispatch_test::emit_event{})};
        expect(!outcome.has_value());
        expect(outcome.error().code == refrain::error_code::unsupported);
        expect(called == 0);
        expect(bus.subscribers() == std::size_t{3});
    };

    "event/typed bus supports concurrent dispatch and registration"_test = [] {
        ev::typed_bus bus{};
        std::atomic<int> stable_calls{0};
        const auto stable{bus.subscribe<dispatch_test::emit_event>(
            [&stable_calls](const dispatch_test::emit_event &) {
                stable_calls.fetch_add(1, std::memory_order_relaxed);
                return refrain::status_ok();
            },
            ev::event_priority::normal, "stable", 0)};
        expect(stable != 0);
        std::atomic<bool> done{false};
        std::thread mutator{[&] {
            for (int iteration = 0; iteration < 2000; ++iteration) {
                const auto ephemeral{bus.subscribe<dispatch_test::emit_event>(
                    [](const dispatch_test::emit_event &) {
                        return refrain::status_ok();
                    },
                    ev::event_priority::low, "ephemeral",
                    static_cast<std::size_t>(iteration))};
                bus.unsubscribe(ephemeral);
            }
            done.store(true, std::memory_order_release);
        }};
        std::thread dispatcher{[&] {
            for (int iteration = 0; iteration < 2000; ++iteration) {
                (void)bus.dispatch_emit(
                    dispatch_test::emit_event{.value = iteration});
            }
        }};
        std::thread observer{[&] {
            while (!done.load(std::memory_order_acquire)) {
                (void)bus.listener_count(
                    ev::type_of<dispatch_test::emit_event>());
                (void)bus.subscribers();
            }
        }};
        mutator.join();
        dispatcher.join();
        observer.join();
        expect(stable_calls.load() == 2000);
        expect(bus.subscribers() == std::size_t{1});
        bus.unsubscribe(stable);
        expect(bus.subscribers() == std::size_t{0});
    };
};
