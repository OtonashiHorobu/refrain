// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

// Connection-scoped async work is bounded per connection and retired before
// the session is released. The scripted codec and recording transport drive
// connections without sockets or an I/O thread.

#include <refrain/core/config.hpp>
#include <refrain/net/protocol_codec.hpp>
#include <refrain/net/server.hpp>
#include <refrain/net/transport.hpp>
#include <refrain/protocol/current.hpp>

#include <boost/ut.hpp>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

namespace {

using boost::ut::expect;
using boost::ut::suite;
using refrain::status_ok;
using namespace boost::ut::literals;

namespace net = refrain::net;
using namespace std::chrono_literals;

struct gate {
    std::mutex mutex{};
    std::condition_variable cv{};
    bool signalled{false};

    void set() {
        const std::lock_guard lock{mutex};
        signalled = true;
        cv.notify_all();
    }

    [[nodiscard]] auto wait(std::chrono::milliseconds timeout = 5s) -> bool {
        std::unique_lock lock{mutex};
        return cv.wait_for(lock, timeout, [&] { return signalled; });
    }
};

struct count_gate {
    std::mutex mutex{};
    std::condition_variable cv{};
    int count{0};
    int target{1};

    explicit count_gate(int expected) : target{expected} {}

    void increment() {
        const std::lock_guard lock{mutex};
        ++count;
        cv.notify_all();
    }

    [[nodiscard]] auto wait(std::chrono::milliseconds timeout = 5s) -> bool {
        std::unique_lock lock{mutex};
        return cv.wait_for(lock, timeout, [&] { return count >= target; });
    }
};

struct release_latch {
    std::mutex mutex{};
    std::condition_variable cv{};
    bool released{false};

    void wait() {
        std::unique_lock lock{mutex};
        cv.wait(lock, [&] { return released; });
    }

    void release() {
        const std::lock_guard lock{mutex};
        released = true;
        cv.notify_all();
    }
};

/// Suspends without registering a wake-up with the connection's task group.
struct suspend_without_resume {
    [[nodiscard]] auto await_ready() const noexcept -> bool { return false; }
    void await_suspend(std::coroutine_handle<>) const noexcept {}
    [[nodiscard]] auto await_resume() const noexcept -> refrain::status {
        return status_ok();
    }
};

class scripted_codec final : public net::protocol_codec {
    // The codec owns version identity: a scripted stub declares the same
    // window the real 777 codec publishes so the handshake admits its
    // simulated clients instead of relying on the base default, which
    // accepts nothing.
    [[nodiscard]] auto canonical_protocol() const noexcept
        -> std::uint32_t override {
        return refrain::protocol::protocol_number;
    }
    [[nodiscard]] auto accepts_protocol(std::uint32_t protocol) const
        -> bool override {
        return protocol == refrain::protocol::protocol_number;
    }
    [[nodiscard]] auto accepted_versions() const noexcept
        -> std::string_view override {
        return refrain::protocol::protocol_window;
    }

  public:
    void create_connection(std::uint64_t connection) override {
        const std::lock_guard lock{mutex_};
        live_.insert(connection);
    }
    void close_connection(std::uint64_t connection) override {
        const std::lock_guard lock{mutex_};
        ++released_[connection];
        live_.erase(connection);
    }
    [[nodiscard]] auto set_compression(std::uint64_t, std::int32_t)
        -> refrain::status override {
        return status_ok();
    }
    [[nodiscard]] auto set_cipher(std::uint64_t, std::span<const std::byte>,
                                  std::span<const std::byte>)
        -> refrain::status override {
        return status_ok();
    }
    [[nodiscard]] auto feed(std::uint64_t, std::span<const std::byte>)
        -> refrain::status override {
        return status_ok();
    }
    [[nodiscard]] auto next_packet(std::uint64_t, std::uint32_t &,
                                   std::span<const std::byte> &)
        -> refrain::result<bool> override {
        return false;
    }
    [[nodiscard]] auto send_packet(std::uint64_t, std::uint32_t,
                                   std::span<const std::byte>)
        -> refrain::status override {
        return status_ok();
    }
    [[nodiscard]] auto take_outbound(std::uint64_t,
                                     std::span<const std::byte> &)
        -> bool override {
        return false;
    }
    void notify_state(std::uint64_t, net::connection_state) override {}
    [[nodiscard]] auto transition(std::uint64_t, net::protocol_event event)
        -> net::connection_state override {
        switch (event) {
        case net::protocol_event::status_request:
            return net::connection_state::status;
        case net::protocol_event::login_request:
            return net::connection_state::login;
        case net::protocol_event::login_acknowledged:
            return net::connection_state::configuration;
        case net::protocol_event::configuration_acknowledged:
            return net::connection_state::play;
        }
        return net::connection_state::handshake;
    }

    [[nodiscard]] auto released(std::uint64_t connection) -> int {
        const std::lock_guard lock{mutex_};
        const auto found{released_.find(connection)};
        return found == released_.end() ? 0 : found->second;
    }

  private:
    std::mutex mutex_{};
    std::unordered_map<std::uint64_t, int> released_{};
    std::set<std::uint64_t> live_{};
};

struct transport_record {
    net::transport_handler handler{};
};

class recording_transport final : public net::transport {
  public:
    explicit recording_transport(std::shared_ptr<transport_record> record)
        : record_{std::move(record)} {}

    [[nodiscard]] auto listen(const net::endpoint &)
        -> refrain::status override {
        return status_ok();
    }
    [[nodiscard]] auto connect(const net::endpoint &)
        -> refrain::result<std::uint64_t> override {
        return 1;
    }
    void send(std::uint64_t, std::span<const std::byte>) override {}
    void close(std::uint64_t connection) override {
        if (record_->handler.on_close) {
            record_->handler.on_close(connection, "closed locally");
        }
    }
    void stop() noexcept override {}
    [[nodiscard]] auto connection_count() const -> std::size_t override {
        return 0;
    }
    [[nodiscard]] auto local_port() const -> std::uint16_t override {
        return 25565;
    }
    [[nodiscard]] auto descriptor() const
        -> net::transport_descriptor override {
        return net::transport_descriptor{.provider = "connection-tasks"};
    }

  private:
    std::shared_ptr<transport_record> record_;
};

struct fixture {
    std::shared_ptr<transport_record> wire{
        std::make_shared<transport_record>()};
    std::shared_ptr<scripted_codec> codec{std::make_shared<scripted_codec>()};
    std::unique_ptr<net::server> running{};
    std::filesystem::path dir{};
    std::string error{};

    fixture() {
        dir =
            std::filesystem::temp_directory_path() /
            ("refrain-net-connection-tasks-" +
             std::to_string(static_cast<unsigned long long>(
                 std::chrono::steady_clock::now().time_since_epoch().count())));
        std::filesystem::create_directories(dir);
        {
            std::ofstream stream{dir / "network.toml",
                                 std::ios::binary | std::ios::trunc};
            stream << "bind_host = \"127.0.0.1\"\nport = 0\n"
                      "online_mode = false\nmax_connections = 64\n"
                      "max_connection_tasks = 2\n"
                      "max_connection_task_bytes = 64\n"
                      "connection_task_drain_ms = 50\n";
        }
        auto store{refrain::core::config::store::empty()};
        static_cast<void>(store.mount(
            {.name = "network", .path = (dir / "network.toml").string()}));
        static_cast<void>(store.load_all());
        auto view{store.module("network")};
        if (!view) {
            error = "network.toml did not load";
            return;
        }
        net::server_inputs inputs{};
        inputs.protocol = codec;
        const auto wire_copy{wire};
        inputs.make_transport = [wire_copy](net::transport_handler handler,
                                            std::size_t) {
            wire_copy->handler = std::move(handler);
            return refrain::result<std::unique_ptr<net::transport>>{
                std::make_unique<recording_transport>(wire_copy)};
        };
        auto started{net::server::start(std::move(inputs), *view)};
        if (!started) {
            error = started.error().message;
            return;
        }
        running = std::move(*started);
    }

    ~fixture() {
        if (running) {
            running->stop();
        }
        std::error_code code;
        std::filesystem::remove_all(dir, code);
    }

    fixture(const fixture &) = delete;
    auto operator=(const fixture &) -> fixture & = delete;

    void open(std::uint64_t connection) { wire->handler.on_open(connection); }

    void drop(std::uint64_t connection) {
        wire->handler.on_close(connection, "connection reset by peer");
    }
};

[[nodiscard]] auto idle_task(montage::task_context &ctx) -> montage::task {
    auto status = co_await ctx.sleep_for(30s);
    co_return status;
}

suite<"net/connection-tasks"> server_connection_task_tests = [] {
    "net/server enforces per-connection task and byte limits independently"_test =
        [] {
            fixture test{};
            expect(static_cast<bool>(test.running));
            if (!test.running) {
                return;
            }
            constexpr std::uint64_t first{1};
            constexpr std::uint64_t second{2};
            constexpr std::uint64_t fresh{3};
            test.open(first);
            test.open(second);

            count_gate started{4};
            std::atomic<int> first_completions{0};
            std::atomic<int> second_completions{0};
            expect(test.running
                       ->submit_connection_task(
                           first,
                           [&](montage::task_context &ctx) -> montage::task {
                               started.increment();
                               auto status = co_await ctx.sleep_for(30s);
                               co_return status;
                           },
                           [&](refrain::status) {
                               first_completions.fetch_add(1);
                           },
                           48)
                       .has_value());
            expect(test.running
                       ->submit_connection_task(
                           first,
                           [&](montage::task_context &ctx) -> montage::task {
                               started.increment();
                               auto status = co_await ctx.sleep_for(30s);
                               co_return status;
                           },
                           [&](refrain::status) {
                               first_completions.fetch_add(1);
                           },
                           16)
                       .has_value());
            auto first_full = test.running->submit_connection_task(
                first, idle_task, nullptr, 0);
            expect(!first_full);
            if (!first_full) {
                expect(first_full.error().code ==
                       refrain::error_code::limit_exceeded);
            }

            auto too_large = test.running->submit_connection_task(
                second, idle_task, nullptr, 65);
            expect(!too_large);
            if (!too_large) {
                expect(too_large.error().code ==
                       refrain::error_code::limit_exceeded);
            }
            expect(test.running
                       ->submit_connection_task(
                           second,
                           [&](montage::task_context &ctx) -> montage::task {
                               started.increment();
                               auto status = co_await ctx.sleep_for(30s);
                               co_return status;
                           },
                           [&](refrain::status) {
                               second_completions.fetch_add(1);
                           },
                           64)
                       .has_value());
            auto second_bytes = test.running->submit_connection_task(
                second, idle_task, nullptr, 1);
            expect(!second_bytes);
            if (!second_bytes) {
                expect(second_bytes.error().code ==
                       refrain::error_code::limit_exceeded);
            }
            expect(test.running
                       ->submit_connection_task(
                           second,
                           [&](montage::task_context &ctx) -> montage::task {
                               started.increment();
                               auto status = co_await ctx.sleep_for(30s);
                               co_return status;
                           },
                           [&](refrain::status) {
                               second_completions.fetch_add(1);
                           })
                       .has_value());
            auto second_full = test.running->submit_connection_task(
                second, idle_task, nullptr, 0);
            expect(!second_full);
            if (!second_full) {
                expect(second_full.error().code ==
                       refrain::error_code::limit_exceeded);
            }
            expect(started.wait());

            // Closing the first connection drains its work without touching
            // the second connection's budget.
            test.drop(first);
            expect(first_completions.load() == 0);
            expect(test.codec->released(first) == 1);
            auto closed_submit = test.running->submit_connection_task(
                first, idle_task, nullptr, 0);
            expect(!closed_submit);
            if (!closed_submit) {
                expect(closed_submit.error().code ==
                       refrain::error_code::not_found);
            }
            auto second_still_full = test.running->submit_connection_task(
                second, idle_task, nullptr, 0);
            expect(!second_still_full);
            if (!second_still_full) {
                expect(second_still_full.error().code ==
                       refrain::error_code::limit_exceeded);
            }

            test.drop(second);
            expect(second_completions.load() == 0);
            expect(test.codec->released(second) == 1);

            // A new connection starts with a fresh budget.
            test.open(fresh);
            auto empty_work =
                test.running->submit_connection_task(fresh, {}, nullptr, 0);
            expect(!empty_work);
            if (!empty_work) {
                expect(empty_work.error().code ==
                       refrain::error_code::invalid_argument);
            }
            expect(test.running
                       ->submit_connection_task(fresh, idle_task, nullptr, 64)
                       .has_value());
            expect(test.running
                       ->submit_connection_task(fresh, idle_task, nullptr, 0)
                       .has_value());
            auto fresh_full = test.running->submit_connection_task(
                fresh, idle_task, nullptr, 0);
            expect(!fresh_full);
            if (!fresh_full) {
                expect(fresh_full.error().code ==
                       refrain::error_code::limit_exceeded);
            }
            auto unknown = test.running->submit_connection_task(9999, idle_task,
                                                                nullptr, 0);
            expect(!unknown);
            if (!unknown) {
                expect(unknown.error().code == refrain::error_code::not_found);
            }
            test.drop(fresh);
        };

    "net/server close waits for an active connection task and destroys suspended ones"_test =
        [] {
            fixture test{};
            expect(static_cast<bool>(test.running));
            if (!test.running) {
                return;
            }
            constexpr std::uint64_t connection{10};
            test.open(connection);
            gate suspended_started;
            gate suspended_destroyed;
            gate active_entered;
            gate active_finished;
            release_latch latch;
            std::atomic<int> completions{0};
            std::atomic<refrain::error_code> active_status{
                refrain::error_code::success};
            struct suspended_guard {
                gate *destroyed;
                ~suspended_guard() { destroyed->set(); }
            };

            // The suspended task starts first and ignores cancellation; it is
            // destroyed synchronously when the connection's grace expires.
            expect(test.running
                       ->submit_connection_task(
                           connection,
                           [&](montage::task_context &) -> montage::task {
                               suspended_guard guard{&suspended_destroyed};
                               suspended_started.set();
                               auto status = co_await suspend_without_resume{};
                               co_return status;
                           },
                           [&](refrain::status) { completions.fetch_add(1); })
                       .has_value());
            expect(suspended_started.wait());
            expect(test.running
                       ->submit_connection_task(
                           connection,
                           [&](montage::task_context &ctx) -> montage::task {
                               active_entered.set();
                               latch.wait();
                               auto status = ctx.validate();
                               active_status.store(
                                   status ? refrain::error_code::success
                                          : status.error().code);
                               active_finished.set();
                               co_return status;
                           },
                           [&](refrain::status) { completions.fetch_add(1); })
                       .has_value());
            expect(active_entered.wait());

            std::atomic<bool> close_returned{false};
            std::thread closer{[&] {
                test.drop(connection);
                close_returned.store(true);
            }};
            // The suspended frame's destructor fires on the close thread at
            // grace expiry, proving the close is draining while the active
            // task still retains the connection state.
            expect(suspended_destroyed.wait());
            expect(!close_returned.load());
            expect(test.codec->released(connection) == 0);
            expect(completions.load() == 0);
            auto closing_submit = test.running->submit_connection_task(
                connection, idle_task, nullptr, 0);
            expect(!closing_submit);
            if (!closing_submit) {
                expect(closing_submit.error().code ==
                       refrain::error_code::not_found);
            }

            latch.release();
            expect(active_finished.wait());
            closer.join();
            expect(close_returned.load());
            expect(active_status.load() == refrain::error_code::stale);
            expect(test.codec->released(connection) == 1);
            expect(completions.load() == 0);
            auto closed_submit = test.running->submit_connection_task(
                connection, idle_task, nullptr, 0);
            expect(!closed_submit);
            if (!closed_submit) {
                expect(closed_submit.error().code ==
                       refrain::error_code::not_found);
            }
        };

    "net/server stop retires connection task groups and discards completions"_test =
        [] {
            fixture test{};
            expect(static_cast<bool>(test.running));
            if (!test.running) {
                return;
            }
            constexpr std::uint64_t connection{20};
            test.open(connection);
            gate started;
            std::atomic<int> completions{0};
            expect(test.running
                       ->submit_connection_task(
                           connection,
                           [&](montage::task_context &ctx) -> montage::task {
                               started.set();
                               auto status = co_await ctx.sleep_for(30s);
                               co_return status;
                           },
                           [&](refrain::status) { completions.fetch_add(1); })
                       .has_value());
            expect(started.wait());
            test.running->stop();
            expect(completions.load() == 0);
            expect(test.codec->released(connection) == 1);
            auto after_stop = test.running->submit_connection_task(
                connection, idle_task, nullptr, 0);
            expect(!after_stop);
            if (!after_stop) {
                expect(after_stop.error().code ==
                       refrain::error_code::not_found);
            }
        };
};

} // namespace
