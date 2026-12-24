// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/core/log.hpp>
#include <refrain/net/transport.hpp>

#include <asio/bind_executor.hpp>
#include <asio/connect.hpp>
#include <asio/executor_work_guard.hpp>
#include <asio/io_context.hpp>
#include <asio/ip/tcp.hpp>
#include <asio/post.hpp>
#include <asio/read.hpp>
#include <asio/steady_timer.hpp>
#include <asio/strand.hpp>
#include <asio/write.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <deque>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <system_error>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

#include <fmt/format.h>

namespace refrain::net {
namespace {

using tcp = asio::ip::tcp;

constexpr auto initial_accept_backoff{std::chrono::milliseconds{10}};
constexpr auto max_accept_backoff{std::chrono::milliseconds{1000}};
constexpr auto accept_error_report_interval{std::chrono::seconds{5}};

[[nodiscard]] auto transport_failure(std::string_view message) -> error {
    return make_error(error_code::io_error, message);
}

} // namespace

namespace detail {

/// Accept-path fault counters used by deterministic backoff tests. Production
/// leaves `pending_failures` at zero so accept errors come only from Asio.
struct accept_fault_control {
    std::atomic<int> pending_failures{0};
    std::atomic<int> error_value{0};
    std::atomic<bool> armed{false};
    std::atomic<std::uint64_t> attempts{0};
    std::atomic<std::uint64_t> backoff_waits{0};
};

[[nodiscard]] auto accept_fault_control_state() noexcept
    -> accept_fault_control & {
    static accept_fault_control state{};
    return state;
}

void set_accept_failures(int count, int error_value) noexcept {
    auto &state{accept_fault_control_state()};
    state.error_value.store(error_value, std::memory_order_relaxed);
    state.pending_failures.store(count, std::memory_order_relaxed);
    state.armed.store(count > 0, std::memory_order_release);
    if (count == 0) {
        state.attempts.store(0, std::memory_order_release);
        state.backoff_waits.store(0, std::memory_order_release);
    }
}

void queue_accept_failures(int count, int error_value) noexcept {
    auto &state{accept_fault_control_state()};
    state.error_value.store(error_value, std::memory_order_relaxed);
    state.pending_failures.store(count, std::memory_order_relaxed);
}

[[nodiscard]] auto accept_attempt_count() noexcept -> std::uint64_t {
    return accept_fault_control_state().attempts.load(
        std::memory_order_relaxed);
}

[[nodiscard]] auto accept_backoff_count() noexcept -> std::uint64_t {
    return accept_fault_control_state().backoff_waits.load(
        std::memory_order_acquire);
}

} // namespace detail

namespace {

class transport_impl final : public transport {
  public:
    transport_impl(transport_handler handler, std::size_t io_threads);
    ~transport_impl() override;

    [[nodiscard]] auto listen(const endpoint &bind) -> status override;
    [[nodiscard]] auto connect(const endpoint &target)
        -> result<std::uint64_t> override;
    void send(std::uint64_t connection,
              std::span<const std::byte> bytes) override;
    void close(std::uint64_t connection) override;
    void stop() noexcept override;
    [[nodiscard]] auto connection_count() const -> std::size_t override;
    [[nodiscard]] auto backlog(std::uint64_t connection) const
        -> std::size_t override;
    void set_connection_limit(std::size_t limit) override;
    void set_write_queue_limits(std::size_t per_connection,
                                std::size_t total) override;
    [[nodiscard]] auto peer_address(std::uint64_t connection) const
        -> std::string override;
    [[nodiscard]] auto local_port() const -> std::uint16_t override;
    [[nodiscard]] auto descriptor() const -> transport_descriptor override;

  private:
    struct session final : std::enable_shared_from_this<session> {
        session(transport_impl &owner_value, std::uint64_t id_value,
                tcp::socket socket_value)
            : owner{&owner_value}, id{id_value},
              socket{std::move(socket_value)},
              strand{asio::make_strand(owner->context_)} {}

        void start() {
            connected.store(true, std::memory_order_relaxed);
            reader();
            writer();
        }

        void reader();
        void writer();
        void send_copy(std::vector<std::byte> bytes);
        void finish(std::string reason);

        transport_impl *owner;
        std::uint64_t id;
        tcp::socket socket;
        asio::strand<asio::io_context::executor_type> strand;
        std::array<std::byte, 64 * 1024> read_buffer{};
        std::deque<std::vector<std::byte>> writes{};
        /// Bytes currently queued for the socket. A client that stops reading
        /// would otherwise grow this without bound, so the session is closed
        /// once the backlog passes the per-connection or the aggregate cap.
        std::atomic<std::size_t> queued_bytes{0};
        std::atomic<bool> connected{false};
        bool writing{false};
        std::atomic<bool> closed{false};
    };

    void accept_next();
    void handle_accept_error(const std::error_code &error);
    void schedule_accept_backoff();
    void remove(std::uint64_t connection);
    [[nodiscard]] auto session_for(std::uint64_t connection) const
        -> std::shared_ptr<session>;
    /// Subtract `bytes` from the aggregate backlog without underflowing when
    /// a close and a completed write race.
    void release_queued_bytes(std::size_t bytes) noexcept;

    transport_handler handler_{};
    asio::io_context context_{};
    /// Listener operations and accept backoff stay on this strand so a second
    /// I/O thread cannot race session setup or close the acceptor mid-accept.
    asio::strand<asio::io_context::executor_type> control_strand_{
        asio::make_strand(context_)};
    asio::steady_timer backoff_timer_{control_strand_};
    using work_guard =
        asio::executor_work_guard<asio::io_context::executor_type>;
    std::optional<work_guard> work_{};
    std::unique_ptr<tcp::acceptor> acceptor_{};
    mutable std::mutex mutex_{};
    std::unordered_map<std::uint64_t, std::shared_ptr<session>> sessions_{};
    std::atomic<std::uint64_t> next_id_{1};
    std::atomic<std::uint16_t> local_port_{0};
    /// Inbound session ceiling; zero means unlimited. Set once by the owner
    /// before `listen` and read in the accept callback.
    std::atomic<std::size_t> connection_limit_{0};
    /// Outbound queue ceilings: 8 MiB for one connection and 64 MiB for the
    /// transport together. A process with 28 accepted players can therefore
    /// hold at most 64 MiB of undelivered frames instead of 448 MiB.
    static constexpr std::size_t default_write_queue_bytes{8U * 1024U * 1024U};
    static constexpr std::size_t default_write_queue_bytes_total{64U * 1024U *
                                                                 1024U};
    std::atomic<std::size_t> write_queue_limit_{default_write_queue_bytes};
    std::atomic<std::size_t> write_queue_limit_total_{
        default_write_queue_bytes_total};
    std::atomic<std::size_t> write_queued_total_{0};
    std::vector<std::thread> threads_{};
    std::atomic<bool> stopping_{false};
    /// Only the transport that claims an armed fault injection records its
    /// accept attempts and injects errors, so unrelated transports cannot
    /// disturb a backoff test.
    bool fault_target_{false};
    /// Current accept-error delay, growing exponentially up to
    /// `max_accept_backoff` and reset after a successful accept.
    std::chrono::milliseconds accept_backoff_{initial_accept_backoff};
    std::optional<std::error_code> last_accept_error_{};
    std::chrono::steady_clock::time_point last_accept_error_at_{};
};

transport_impl::transport_impl(transport_handler handler,
                               std::size_t io_threads)
    : handler_{std::move(handler)}, work_{asio::make_work_guard(context_)} {
    auto &fault{detail::accept_fault_control_state()};
    fault_target_ = fault.armed.exchange(false, std::memory_order_acq_rel);
    threads_.reserve(io_threads);
    try {
        for (std::size_t index{0}; index < io_threads; ++index) {
            threads_.emplace_back([this, index] {
                log::set_thread_name("net-io-" + std::to_string(index));
                context_.run();
            });
        }
    } catch (...) {
        work_.reset();
        context_.stop();
        for (auto &thread : threads_) {
            if (thread.joinable()) {
                thread.join();
            }
        }
        throw;
    }
}

transport_impl::~transport_impl() { stop(); }

auto transport_impl::listen(const endpoint &bind) -> status {
    std::error_code error{};
    auto address{asio::ip::make_address(bind.host, error)};
    if (error) {
        return std::unexpected{transport_failure(
            fmt::format("listener address '{}' is invalid: {}", bind.host,
                        error.message()))};
    }
    auto acceptor{std::make_unique<tcp::acceptor>(control_strand_)};
    const tcp::endpoint target{address, bind.port};
    acceptor->open(target.protocol(), error);
    if (error) {
        return std::unexpected{transport_failure(
            fmt::format("listener open failed: {}", error.message()))};
    }
    acceptor->set_option(tcp::acceptor::reuse_address{true}, error);
    if (error) {
        return std::unexpected{transport_failure(
            fmt::format("listener reuse_address failed: {}", error.message()))};
    }
    acceptor->bind(target, error);
    if (error) {
        return std::unexpected{transport_failure(
            fmt::format("listener bind failed: {}", error.message()))};
    }
    acceptor->listen(asio::socket_base::max_listen_connections, error);
    if (error) {
        return std::unexpected{transport_failure(
            fmt::format("listener listen failed: {}", error.message()))};
    }
    local_port_.store(acceptor->local_endpoint(error).port(),
                      std::memory_order_relaxed);
    if (error) {
        return std::unexpected{transport_failure(
            fmt::format("listener endpoint failed: {}", error.message()))};
    }
    acceptor_ = std::move(acceptor);
    asio::post(control_strand_, [this] { accept_next(); });
    return status_ok();
}

void transport_impl::accept_next() {
    if (!acceptor_ || stopping_.load(std::memory_order_acquire)) {
        return;
    }
    if (fault_target_) {
        auto &fault{detail::accept_fault_control_state()};
        fault.attempts.fetch_add(1, std::memory_order_relaxed);
        const int injected_error{
            fault.error_value.load(std::memory_order_relaxed)};
        if (injected_error != 0) {
            int remaining{
                fault.pending_failures.load(std::memory_order_relaxed)};
            while (remaining > 0 &&
                   !fault.pending_failures.compare_exchange_weak(
                       remaining, remaining - 1, std::memory_order_relaxed)) {
            }
            if (remaining > 0) {
                handle_accept_error(
                    std::error_code{injected_error, std::generic_category()});
                return;
            }
        }
    }
    acceptor_->async_accept(asio::bind_executor(
        control_strand_,
        [this](const std::error_code &error, tcp::socket socket) {
            if (error) {
                handle_accept_error(error);
                return;
            }
            accept_backoff_ = initial_accept_backoff;
            last_accept_error_.reset();
            // The connection ceiling is enforced here, before a session
            // owns the socket: an unauthenticated peer cannot make the
            // process accumulate file descriptors or per-session read
            // buffers past the configured bound.
            const auto limit{connection_limit_.load(std::memory_order_relaxed)};
            bool at_limit{false};
            if (limit != 0) {
                const std::lock_guard lock{mutex_};
                at_limit = sessions_.size() >= limit;
            }
            if (at_limit) {
                std::error_code close_error{};
                socket.close(close_error);
            } else {
                const auto id{next_id_.fetch_add(1, std::memory_order_relaxed)};
                auto connection{
                    std::make_shared<session>(*this, id, std::move(socket))};
                {
                    const std::lock_guard lock{mutex_};
                    sessions_.emplace(id, connection);
                }
                // Session setup and all socket callbacks share the session
                // strand, so `on_open` cannot race a reader created by
                // another I/O thread.
                asio::post(connection->strand, [this, connection] {
                    if (stopping_.load(std::memory_order_acquire)) {
                        return;
                    }
                    if (handler_.on_open) {
                        handler_.on_open(connection->id);
                    }
                    connection->start();
                });
            }
            accept_next();
        }));
}

void transport_impl::handle_accept_error(const std::error_code &error) {
    if (stopping_.load(std::memory_order_acquire) ||
        error == asio::error::operation_aborted) {
        return;
    }
    // A persistent accept failure such as EMFILE must not flood the error
    // hook: report a new code promptly, then at most once per interval.
    const auto now{std::chrono::steady_clock::now()};
    const bool should_report{
        !last_accept_error_ || *last_accept_error_ != error ||
        now - last_accept_error_at_ >= accept_error_report_interval};
    if (should_report) {
        last_accept_error_ = error;
        last_accept_error_at_ = now;
        if (handler_.on_error) {
            handler_.on_error(error.message());
        }
    }
    schedule_accept_backoff();
}

void transport_impl::schedule_accept_backoff() {
    if (fault_target_) {
        detail::accept_fault_control_state().backoff_waits.fetch_add(
            1, std::memory_order_release);
    }
    backoff_timer_.expires_after(accept_backoff_);
    accept_backoff_ = std::min(accept_backoff_ * 2, max_accept_backoff);
    backoff_timer_.async_wait(asio::bind_executor(
        control_strand_, [this](const std::error_code &error) {
            if (!error && !stopping_.load(std::memory_order_acquire)) {
                accept_next();
            }
        }));
}

auto transport_impl::connect(const endpoint &target) -> result<std::uint64_t> {
    const auto id{next_id_.fetch_add(1, std::memory_order_relaxed)};
    auto socket{tcp::socket{context_}};
    auto connection{std::make_shared<session>(*this, id, std::move(socket))};
    {
        const std::lock_guard lock{mutex_};
        sessions_.emplace(id, connection);
    }
    auto resolver{std::make_shared<tcp::resolver>(context_)};
    resolver->async_resolve(
        target.host, std::to_string(target.port),
        asio::bind_executor(
            connection->strand,
            [this, connection,
             resolver](const std::error_code &error,
                       const tcp::resolver::results_type &results) {
                if (error) {
                    connection->finish(
                        fmt::format("resolve failed: {}", error.message()));
                    return;
                }
                asio::async_connect(
                    connection->socket, results,
                    asio::bind_executor(
                        connection->strand,
                        [this, connection](const std::error_code &connect_error,
                                           const tcp::endpoint & /*endpoint*/) {
                            if (connect_error) {
                                connection->finish(
                                    fmt::format("connect failed: {}",
                                                connect_error.message()));
                                return;
                            }
                            if (handler_.on_open) {
                                handler_.on_open(connection->id);
                            }
                            connection->start();
                        }));
            }));
    return id;
}

auto transport_impl::backlog(std::uint64_t connection) const -> std::size_t {
    const auto target{session_for(connection)};
    if (!target) {
        return 0;
    }
    return target->queued_bytes.load(std::memory_order_relaxed);
}

void transport_impl::send(std::uint64_t connection,
                          std::span<const std::byte> bytes) {
    auto target{session_for(connection)};
    if (!target) {
        return;
    }
    target->send_copy(std::vector<std::byte>{bytes.begin(), bytes.end()});
}

void transport_impl::close(std::uint64_t connection) {
    auto target{session_for(connection)};
    if (!target) {
        return;
    }
    asio::post(target->strand, [target] { target->finish("closed locally"); });
}

void transport_impl::stop() noexcept {
    if (stopping_.exchange(true, std::memory_order_acq_rel)) {
        return;
    }
    std::vector<std::shared_ptr<session>> connections{};
    {
        const std::lock_guard lock{mutex_};
        connections.reserve(sessions_.size());
        for (auto &[id, connection] : sessions_) {
            connections.push_back(connection);
            static_cast<void>(id);
        }
    }
    asio::post(control_strand_, [this] {
        std::error_code error{};
        static_cast<void>(backoff_timer_.cancel());
        if (acceptor_) {
            acceptor_->close(error);
            acceptor_.reset();
        }
    });
    for (auto &connection : connections) {
        auto strand{connection->strand};
        asio::post(context_, asio::bind_executor(
                                 strand, [target = std::move(connection)] {
                                     target->finish("transport stopped");
                                 }));
    }
    work_.reset();
    context_.stop();
    for (auto &thread : threads_) {
        if (thread.joinable()) {
            thread.join();
        }
    }
    threads_.clear();
    const std::lock_guard lock{mutex_};
    sessions_.clear();
}

auto transport_impl::connection_count() const -> std::size_t {
    const std::lock_guard lock{mutex_};
    return sessions_.size();
}

void transport_impl::set_connection_limit(std::size_t limit) {
    connection_limit_.store(limit, std::memory_order_relaxed);
}

void transport_impl::set_write_queue_limits(std::size_t per_connection,
                                            std::size_t total) {
    if (per_connection != 0) {
        write_queue_limit_.store(per_connection, std::memory_order_relaxed);
    }
    if (total != 0) {
        write_queue_limit_total_.store(total, std::memory_order_relaxed);
    }
}

void transport_impl::release_queued_bytes(std::size_t bytes) noexcept {
    auto current{write_queued_total_.load(std::memory_order_relaxed)};
    while (!write_queued_total_.compare_exchange_weak(
        current, current > bytes ? current - bytes : 0U,
        std::memory_order_relaxed)) {
    }
}

auto transport_impl::peer_address(std::uint64_t connection) const
    -> std::string {
    const auto target{session_for(connection)};
    if (!target) {
        return {};
    }
    std::error_code error{};
    const auto endpoint{target->socket.remote_endpoint(error)};
    if (error) {
        return {};
    }
    return endpoint.address().to_string();
}

auto transport_impl::local_port() const -> std::uint16_t {
    return local_port_.load(std::memory_order_relaxed);
}

void transport_impl::remove(std::uint64_t connection) {
    const std::lock_guard lock{mutex_};
    sessions_.erase(connection);
}

auto transport_impl::session_for(std::uint64_t connection) const
    -> std::shared_ptr<session> {
    const std::lock_guard lock{mutex_};
    const auto found{sessions_.find(connection)};
    return found == sessions_.end() ? nullptr : found->second;
}

void transport_impl::session::reader() {
    if (closed.load(std::memory_order_acquire)) {
        return;
    }
    socket.async_read_some(
        asio::buffer(read_buffer),
        asio::bind_executor(
            strand, [self = shared_from_this()](const std::error_code &error,
                                                std::size_t transferred) {
                if (self->closed.load(std::memory_order_acquire)) {
                    return;
                }
                if (error) {
                    self->finish(error.message());
                    return;
                }
                if (self->owner->handler_.on_data) {
                    self->owner->handler_.on_data(
                        self->id, std::span<const std::byte>{
                                      self->read_buffer.data(), transferred});
                }
                self->reader();
            }));
}

void transport_impl::session::writer() {
    if (closed.load(std::memory_order_acquire) ||
        !connected.load(std::memory_order_acquire) || writes.empty()) {
        return;
    }
    writing = true;
    asio::async_write(
        socket, asio::buffer(writes.front()),
        asio::bind_executor(
            strand, [self = shared_from_this()](const std::error_code &error,
                                                std::size_t /*transferred*/) {
                self->writing = false;
                if (self->closed.load(std::memory_order_acquire)) {
                    return;
                }
                if (error) {
                    self->finish(error.message());
                    return;
                }
                const auto delivered{self->writes.front().size()};
                self->owner->release_queued_bytes(delivered);
                const auto queued{
                    self->queued_bytes.load(std::memory_order_relaxed)};
                self->queued_bytes.store(queued > delivered ? queued - delivered
                                                            : 0U,
                                         std::memory_order_relaxed);
                self->writes.pop_front();
                self->writer();
            }));
}

void transport_impl::session::send_copy(std::vector<std::byte> bytes) {
    asio::post(strand, [self = shared_from_this(),
                        data = std::move(bytes)]() mutable {
        if (self->closed.load(std::memory_order_acquire)) {
            return;
        }
        const auto queued{self->queued_bytes.load(std::memory_order_relaxed)};
        const auto limit{
            self->owner->write_queue_limit_.load(std::memory_order_relaxed)};
        if (limit != 0 && queued + data.size() > limit) {
            self->finish("write backlog");
            return;
        }
        self->owner->write_queued_total_.fetch_add(data.size(),
                                                   std::memory_order_relaxed);
        const auto total_limit{self->owner->write_queue_limit_total_.load(
            std::memory_order_relaxed)};
        if (total_limit != 0 && self->owner->write_queued_total_.load(
                                    std::memory_order_relaxed) > total_limit) {
            self->owner->release_queued_bytes(data.size());
            self->finish("write backlog");
            return;
        }
        self->queued_bytes.store(queued + data.size(),
                                 std::memory_order_relaxed);
        self->writes.push_back(std::move(data));
        if (!self->writing) {
            self->writer();
        }
    });
}

void transport_impl::session::finish(std::string reason) {
    bool expected{false};
    if (!closed.compare_exchange_strong(expected, true,
                                        std::memory_order_acq_rel)) {
        return;
    }
    connected.store(false, std::memory_order_relaxed);
    // Frames still queued when the session ends no longer count against the
    // aggregate budget.
    const auto remaining{queued_bytes.exchange(0, std::memory_order_relaxed)};
    if (remaining != 0) {
        owner->release_queued_bytes(remaining);
    }
    std::error_code error{};
    socket.close(error);
    owner->remove(id);
    if (owner->handler_.on_close) {
        owner->handler_.on_close(id, reason);
    }
}

} // namespace

auto transport_impl::descriptor() const -> transport_descriptor {
    return transport_descriptor{
        .provider = "asio.tcp",
        .protocol = transport_protocol::tcp,
        .reliable = true,
        .ordered = true,
        .message_oriented = false,
        .mtu = 0,
        .backpressure = false,
    };
}

auto transport::open(transport_handler handler, std::size_t io_threads)
    -> result<std::unique_ptr<transport>> {
    if (io_threads == 0) {
        return std::unexpected{
            make_error(error_code::invalid_argument,
                       "network transport needs at least one I/O thread")};
    }
    try {
        return std::unique_ptr<transport>{
            std::make_unique<transport_impl>(std::move(handler), io_threads)};
    } catch (const std::system_error &failure) {
        return std::unexpected{make_error(
            error_code::io_error,
            fmt::format("network I/O thread failed: {}", failure.what()))};
    }
}

} // namespace refrain::net
