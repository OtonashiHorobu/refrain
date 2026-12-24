// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/net/transport.hpp>

#include <boost/ut.hpp>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <system_error>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace refrain::net::detail {

void set_accept_failures(int count, int error_value) noexcept;
void queue_accept_failures(int count, int error_value) noexcept;
auto accept_attempt_count() noexcept -> std::uint64_t;
auto accept_backoff_count() noexcept -> std::uint64_t;

} // namespace refrain::net::detail

namespace {

using namespace boost::ut;

namespace net = refrain::net;

class fault_reset {
  public:
    ~fault_reset() { net::detail::set_accept_failures(0, 0); }
};

template <typename Predicate>
[[nodiscard]] auto wait_until(Predicate predicate,
                              std::chrono::milliseconds timeout) -> bool {
    const auto deadline{std::chrono::steady_clock::now() + timeout};
    while (!predicate() && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds{5});
    }
    return predicate();
}

const suite tests = [] {
    "net/transport backs off repeated accept failures and throttles errors"_test =
        [] {
            const fault_reset reset{};
            const int too_many_files{
                std::make_error_code(std::errc::too_many_files_open).value()};
            net::detail::set_accept_failures(6, too_many_files);

            std::mutex mutex;
            std::condition_variable changed;
            std::atomic<std::size_t> errors{0};
            std::string first_error{};
            bool server_open{false};

            auto server = net::transport::open(
                net::transport_handler{
                    .on_open =
                        [&](std::uint64_t) {
                            const std::lock_guard lock{mutex};
                            server_open = true;
                            changed.notify_all();
                        },
                    .on_data = [](std::uint64_t, std::span<const std::byte>) {},
                    .on_close = [](std::uint64_t, std::string_view) {},
                    .on_error =
                        [&](std::string_view message) {
                            const std::lock_guard lock{mutex};
                            ++errors;
                            if (first_error.empty()) {
                                first_error = std::string{message};
                            }
                            changed.notify_all();
                        },
                },
                2);
            expect(server.has_value());
            if (!server) {
                return;
            }
            const auto bound{(*server)->listen(
                net::endpoint{.host = "127.0.0.1", .port = 0})};
            expect(bound.has_value());
            if (!bound) {
                (*server)->stop();
                return;
            }
            const auto started{std::chrono::steady_clock::now()};
            const auto ready = [&] {
                return net::detail::accept_attempt_count() >= 7U &&
                       net::detail::accept_backoff_count() >= 6U;
            };
            expect(wait_until([&] { return ready() && errors != 0U; },
                              std::chrono::seconds{5}));
            const auto elapsed{
                std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::steady_clock::now() - started)};
            expect(ready());
            expect(errors == 1U);
            expect(!first_error.empty());
            // Six exponential delays (10, 20, 40, 80, 160, 320ms) must pass
            // before the seventh accept attempt; a tight retry loop cannot.
            expect(elapsed >= std::chrono::milliseconds{400});
            expect(net::detail::accept_backoff_count() >= 6U);

            auto client = net::transport::open(net::transport_handler{
                .on_open = [](std::uint64_t) {},
                .on_data = [](std::uint64_t, std::span<const std::byte>) {},
                .on_close = [](std::uint64_t, std::string_view) {},
                .on_error = [](std::string_view) {},
            });
            expect(client.has_value());
            if (!client) {
                (*server)->stop();
                return;
            }
            const auto connected{(*client)->connect(net::endpoint{
                .host = "127.0.0.1", .port = (*server)->local_port()})};
            expect(connected.has_value());
            {
                std::unique_lock lock{mutex};
                expect(changed.wait_for(lock, std::chrono::seconds{5},
                                        [&] { return server_open; }));
                expect(server_open);
                expect(errors == 1U);
            }
            (*client)->stop();
            (*server)->stop();
        };

    "net/transport stops promptly during a persistent accept backoff"_test =
        [] {
            const fault_reset reset{};
            const int too_many_files{
                std::make_error_code(std::errc::too_many_files_open).value()};
            net::detail::set_accept_failures(1000000, too_many_files);
            const auto backoffs_at_entry{net::detail::accept_backoff_count()};
            const auto attempts_at_entry{net::detail::accept_attempt_count()};

            std::mutex mutex;
            std::condition_variable changed;
            std::atomic<std::size_t> errors{0};
            auto server = net::transport::open(
                net::transport_handler{
                    .on_open = [](std::uint64_t) {},
                    .on_data = [](std::uint64_t, std::span<const std::byte>) {},
                    .on_close = [](std::uint64_t, std::string_view) {},
                    .on_error =
                        [&](std::string_view) {
                            const std::lock_guard lock{mutex};
                            ++errors;
                            changed.notify_all();
                        },
                },
                2);
            expect(server.has_value());
            if (!server) {
                return;
            }
            const auto bound{(*server)->listen(
                net::endpoint{.host = "127.0.0.1", .port = 0})};
            expect(bound.has_value());
            if (!bound) {
                (*server)->stop();
                return;
            }
            const auto listen_time{std::chrono::steady_clock::now()};
            expect(wait_until(
                [&] {
                    return net::detail::accept_backoff_count() -
                                   backoffs_at_entry >=
                               7U &&
                           errors != 0U;
                },
                std::chrono::seconds{5}));
            expect(net::detail::accept_backoff_count() - backoffs_at_entry >=
                   7U);
            const auto backoff_elapsed{
                std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::steady_clock::now() - listen_time)};
            // Seven exponential delays (10..640ms) must have elapsed, leaving
            // a 640ms backoff timer active when shutdown begins.
            expect(backoff_elapsed >= std::chrono::milliseconds{550});
            expect(errors == 1U);

            const auto stop_started{std::chrono::steady_clock::now()};
            (*server)->stop();
            const auto stop_elapsed{
                std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::steady_clock::now() - stop_started)};
            // Shutdown must cancel the pending 640ms timer rather than wait
            // for it to expire.
            expect(stop_elapsed < std::chrono::milliseconds{300});
            const auto attempts_after_stop{net::detail::accept_attempt_count() -
                                           attempts_at_entry};
            std::this_thread::sleep_for(std::chrono::milliseconds{100});
            expect(net::detail::accept_attempt_count() - attempts_at_entry ==
                   attempts_after_stop);
        };

    "net/transport reports a new accept error immediately"_test = [] {
        const fault_reset reset{};
        const int too_many_files{
            std::make_error_code(std::errc::too_many_files_open).value()};
        const int network_down{
            std::make_error_code(std::errc::network_down).value()};
        net::detail::set_accept_failures(3, too_many_files);
        const auto backoffs_at_entry{net::detail::accept_backoff_count()};

        std::mutex mutex;
        std::condition_variable changed;
        std::vector<std::string> messages{};
        std::atomic<std::size_t> errors{0};
        auto server = net::transport::open(
            net::transport_handler{
                .on_open = [](std::uint64_t) {},
                .on_data = [](std::uint64_t, std::span<const std::byte>) {},
                .on_close = [](std::uint64_t, std::string_view) {},
                .on_error =
                    [&](std::string_view message) {
                        const std::lock_guard lock{mutex};
                        messages.emplace_back(message);
                        errors.fetch_add(1, std::memory_order_relaxed);
                        changed.notify_all();
                    },
            },
            2);
        expect(server.has_value());
        if (!server) {
            return;
        }
        const auto bound{
            (*server)->listen(net::endpoint{.host = "127.0.0.1", .port = 0})};
        expect(bound.has_value());
        if (!bound) {
            (*server)->stop();
            return;
        }
        expect(wait_until(
            [&] {
                return net::detail::accept_backoff_count() -
                               backoffs_at_entry >=
                           3U &&
                       errors != 0U;
            },
            std::chrono::seconds{5}));
        expect(errors == 1U);

        net::detail::queue_accept_failures(3, network_down);
        expect(wait_until(
            [&] {
                return errors >= 2U && net::detail::accept_backoff_count() -
                                               backoffs_at_entry >=
                                           6U;
            },
            std::chrono::seconds{3}));
        expect(errors == 2U);
        expect(net::detail::accept_backoff_count() - backoffs_at_entry >= 6U);
        {
            const std::lock_guard lock{mutex};
            expect(messages.size() == 2U);
            if (messages.size() == 2U) {
                expect(!messages[0].empty());
                expect(messages[1] != messages[0]);
            }
        }
        (*server)->stop();
    };

    "net/transport serializes open and socket callbacks per connection"_test =
        [] {
            constexpr std::size_t connection_count{16};
            const std::vector<std::byte> payload{static_cast<std::byte>('o'),
                                                 static_cast<std::byte>('k')};

            std::mutex mutex;
            std::condition_variable changed;
            std::unordered_map<std::uint64_t, bool> active{};
            std::unordered_map<std::uint64_t, std::size_t> bytes_by_id{};
            std::unordered_set<std::uint64_t> opened{};
            std::unordered_set<std::uint64_t> closed{};
            std::size_t data_events{0};
            std::size_t received_bytes{0};
            bool overlap{false};
            bool invalid_order{false};

            std::unique_ptr<net::transport> server{};
            auto server_handler = net::transport_handler{
                .on_open =
                    [&](std::uint64_t id) {
                        {
                            const std::lock_guard lock{mutex};
                            if (active[id] || !opened.insert(id).second) {
                                overlap = true;
                            }
                            active[id] = true;
                        }
                        const auto address{server->peer_address(id)};
                        static_cast<void>(server->backlog(id));
                        static_cast<void>(address);
                        {
                            const std::lock_guard lock{mutex};
                            active[id] = false;
                            changed.notify_all();
                        }
                    },
                .on_data =
                    [&](std::uint64_t id, std::span<const std::byte> bytes) {
                        {
                            const std::lock_guard lock{mutex};
                            if (active[id] || opened.find(id) == opened.end()) {
                                overlap = true;
                            }
                            if (closed.find(id) != closed.end()) {
                                invalid_order = true;
                            }
                            active[id] = true;
                        }
                        // Yield briefly so a racing callback on the same strand
                        // would be observed if setup were not serialized.
                        std::this_thread::yield();
                        {
                            const std::lock_guard lock{mutex};
                            ++data_events;
                            bytes_by_id[id] += bytes.size();
                            received_bytes += bytes.size();
                            active[id] = false;
                            changed.notify_all();
                        }
                    },
                .on_close =
                    [&](std::uint64_t id, std::string_view) {
                        {
                            const std::lock_guard lock{mutex};
                            if (active[id] || opened.find(id) == opened.end()) {
                                overlap = true;
                            }
                            active[id] = true;
                            closed.insert(id);
                        }
                        std::this_thread::yield();
                        {
                            const std::lock_guard lock{mutex};
                            active[id] = false;
                            changed.notify_all();
                        }
                    },
                .on_error = [](std::string_view) {},
            };
            auto opened_server{
                net::transport::open(std::move(server_handler), 4)};
            expect(opened_server.has_value());
            if (!opened_server) {
                return;
            }
            server = std::move(*opened_server);
            const auto bound{
                server->listen(net::endpoint{.host = "127.0.0.1", .port = 0})};
            expect(bound.has_value());
            if (!bound) {
                server->stop();
                return;
            }

            std::unique_ptr<net::transport> client{};
            auto client_handler = net::transport_handler{
                .on_open = [&](std::uint64_t id) { client->send(id, payload); },
                .on_data = [](std::uint64_t, std::span<const std::byte>) {},
                .on_close = [](std::uint64_t, std::string_view) {},
                .on_error = [](std::string_view) {},
            };
            auto opened_client{
                net::transport::open(std::move(client_handler), 4)};
            expect(opened_client.has_value());
            if (!opened_client) {
                server->stop();
                return;
            }
            client = std::move(*opened_client);

            std::vector<std::uint64_t> ids{};
            ids.reserve(connection_count);
            for (std::size_t index{0}; index < connection_count; ++index) {
                auto id{client->connect(net::endpoint{
                    .host = "127.0.0.1", .port = server->local_port()})};
                expect(id.has_value());
                if (id) {
                    ids.push_back(*id);
                }
            }
            {
                std::unique_lock lock{mutex};
                expect(changed.wait_for(lock, std::chrono::seconds{10}, [&] {
                    return opened.size() == connection_count &&
                           received_bytes ==
                               connection_count * payload.size() &&
                           bytes_by_id.size() == connection_count && !overlap;
                }));
            }
            expect(!overlap);
            expect(!invalid_order);
            expect(opened.size() == connection_count);
            expect(data_events >= connection_count);
            expect(received_bytes == connection_count * payload.size());
            {
                const std::lock_guard lock{mutex};
                for (auto id : ids) {
                    expect(bytes_by_id[id] == payload.size());
                }
            }

            for (auto id : ids) {
                client->close(id);
            }
            {
                std::unique_lock lock{mutex};
                expect(changed.wait_for(lock, std::chrono::seconds{10}, [&] {
                    return closed.size() == connection_count && !overlap;
                }));
            }
            expect(!overlap);
            expect(!invalid_order);
            expect(closed.size() == connection_count);

            client->stop();
            server->stop();
        };
};

} // namespace
