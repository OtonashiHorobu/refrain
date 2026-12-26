// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/server/console_service.hpp>

#include "../../src/platform/console_input.hpp"

#include <boost/ut.hpp>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <future>
#include <memory>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

using namespace boost::ut;
using namespace refrain::server;

namespace {

[[nodiscard]] auto tick_info(std::int64_t index = 0)
    -> refrain::core::tick_info {
    return refrain::core::tick_info{
        .index = index,
        .actual = std::chrono::milliseconds{50},
        .sleep = std::chrono::milliseconds{0},
        .missed = 0,
    };
}

struct recorder {
    std::vector<std::string> lines{};
    console_service *service{nullptr};
    std::atomic<bool> *stop{nullptr};

    [[nodiscard]] auto handler() {
        return [this](std::string_view line, const refrain::core::tick_info &) {
            lines.emplace_back(line);
            if (line == "stop" && stop != nullptr) {
                stop->store(true, std::memory_order_release);
            }
            if (line == "again" && service != nullptr) {
                // A command that queues more work must wait for the next tick.
                service->push_command("later");
            }
        };
    }
};

template <typename Predicate>
[[nodiscard]] auto wait_until(std::chrono::milliseconds timeout,
                              Predicate &&ready) -> bool {
    const auto deadline{std::chrono::steady_clock::now() + timeout};
    while (!ready()) {
        if (std::chrono::steady_clock::now() >= deadline) {
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds{1});
    }
    return true;
}

} // namespace

suite<"server/console-service"> console_service_tests = [] {
    "queued lines are drained in order at the next tick"_test = [] {
        recorder record{};
        console_service console{record.handler()};
        std::atomic<bool> stop{false};

        console.push_command("first");
        console.push_text("second\nthird\r\nfourth");
        console.push_command("");
        console.tick(tick_info(), 0, stop);

        expect(record.lines.size() == 4U);
        expect(record.lines[0] == "first");
        expect(record.lines[1] == "second");
        expect(record.lines[2] == "third");
        expect(record.lines[3] == "fourth");
        console.tick(tick_info(1), 1, stop);
        expect(record.lines.size() == 4U) << "an empty tick drains nothing";
    };

    "a line queued while ticking runs on the following tick"_test = [] {
        recorder record{};
        console_service console{record.handler()};
        record.service = &console;
        std::atomic<bool> stop{false};

        console.push_command("again");
        console.tick(tick_info(), 0, stop);
        expect(record.lines.size() == 1U);
        expect(record.lines[0] == "again");

        console.tick(tick_info(1), 1, stop);
        expect(record.lines.size() == 2U);
        expect(record.lines[1] == "later");
    };

    "replay steps run on their tick index only"_test = [] {
        recorder record{};
        console_service console{record.handler()};
        std::atomic<bool> stop{false};
        console.load_replay({
            {.tick = 0, .command = "zero"},
            {.tick = 2, .command = "two"},
            {.tick = 2, .command = "two-b"},
            {.tick = 5, .command = "five"},
        });

        console.tick(tick_info(), 0, stop);
        console.tick(tick_info(1), 1, stop);
        console.tick(tick_info(2), 2, stop);
        console.tick(tick_info(3), 3, stop);

        expect(record.lines.size() == 3U);
        expect(record.lines[0] == "zero");
        expect(record.lines[1] == "two");
        expect(record.lines[2] == "two-b");
    };

    "a stop command ends the replay at that step"_test = [] {
        recorder record{};
        console_service console{record.handler()};
        std::atomic<bool> stop{false};
        record.stop = &stop;
        console.load_replay({
            {.tick = 0, .command = "stop"},
            {.tick = 0, .command = "after"},
        });

        console.tick(tick_info(), 0, stop);
        console.tick(tick_info(1), 1, stop);

        expect(record.lines.size() == 1U);
        expect(record.lines[0] == "stop");
        expect(stop.load(std::memory_order_acquire));
    };

    "pipe lines queue for the next tick until end-of-file"_test = [] {
        refrain::platform::console_stdin_pipe input{};
        expect(input.open()) << "cannot open the console input pipe";
        recorder record{};
        console_service console{record.handler()};
        auto stop{std::make_shared<std::atomic<bool>>(false)};
        console.start_stdin(stop);

        expect(input.write("first\n\nsecond\r\nlast"));
        input.close_write();
        const auto drained{wait_until(std::chrono::seconds{2}, [&] {
            console.tick(tick_info(), 0, *stop);
            return record.lines.size() >= 3U;
        })};

        expect(drained) << "the pipe lines were not queued";
        expect(record.lines.size() == 3U);
        if (record.lines.size() == 3U) {
            expect(record.lines[0] == "first");
            expect(record.lines[1] == "second");
            expect(record.lines[2] == "last");
        }
    };

    "stop exits the console reader while the input pipe stays open"_test = [] {
        refrain::platform::console_stdin_pipe input{};
        expect(input.open()) << "cannot open the console input pipe";
        recorder record{};
        auto stop{std::make_shared<std::atomic<bool>>(false)};
        record.stop = stop.get();
        auto console{std::make_unique<console_service>(record.handler())};
        console->start_stdin(stop);

        expect(input.write("stop\n"));
        // Let the reader consume the line and re-enter its wait before
        // the tick requests stop, so a blocking reader is still parked.
        std::this_thread::sleep_for(std::chrono::milliseconds{40});
        const auto stopped{wait_until(std::chrono::seconds{2}, [&] {
            console->tick(tick_info(), 0, *stop);
            return stop->load(std::memory_order_acquire);
        })};
        expect(stopped) << "the stop command was not queued";
        expect(record.lines.size() == 1U);
        if (!record.lines.empty()) {
            expect(record.lines[0] == "stop");
        }

        auto completion{std::make_shared<std::promise<void>>()};
        auto finished{completion->get_future()};
        std::thread destroyer{[service = std::move(console),
                               completion = std::move(completion)]() mutable {
            service.reset();
            completion->set_value();
        }};
        const auto prompt{finished.wait_for(std::chrono::milliseconds{500})};
        if (prompt != std::future_status::ready) {
            input.close_write();
            finished.wait();
        }
        destroyer.join();
        expect(prompt == std::future_status::ready)
            << "console destruction waited for end-of-file";
        constexpr std::string_view sentinel{"after-stop\n"};
        expect(input.write(sentinel));
        std::this_thread::sleep_for(std::chrono::milliseconds{80});
        expect(input.unread_bytes() == sentinel.size())
            << "a reader still consumed input after console shutdown";
    };
};
