/*
	This Source Code Form is subject to the terms of the Mozilla Public
	License, v. 2.0. If a copy of the MPL was not distributed with this
	file, You can obtain one at http://mozilla.org/MPL/2.0/.
*/

#pragma once

#include "Mutex.hpp"

#include <atomic>
#include <algorithm>
#include <cstddef>
#include <memory>
#include <queue>
#include <type_traits>
#include <unordered_set>
#include <utility>
#include <vector>

/*==================================================================*/
// RadioBand        - A transmission domain (a group of transceivers). RadioBands
//               are independent; events published on one band are only visible
//               to transceivers currently tuned to that band.
// Transceiver - An owned handle for sending and receiving events on a band.
//               It subscribes to event types, fires events, and drains its
//               mailbox with poll().
// Envelope    - A type-erased event carrying a shared, immutable payload.
//
// Delivery contract:
//   - fire() publishes; poll() consumes. Delivery is deferred (no subscriber
//     callback runs during fire()).
//   - An event is delivered to a transceiver only if that transceiver is tuned
//     to the publishing band and subscribed to the event type at enqueue time.
//   - Once enqueued, an event remains in the mailbox until polled or clear() is
//     called, even if the transceiver later joins another band or is orphaned.
/*==================================================================*/

namespace radio_detail {
	using TypeID = const void*;
	using BandID = std::size_t;

	/**
	 * @brief Canonical event value type: cv/ref qualifiers stripped so
	 *        Foo, const Foo, and Foo& name the same event type.
	 */
	template <typename T>
	using EventType = std::remove_cvref_t<T>;

	/**
	 * @brief Per-type identity token.
	 * @note Event type identity is process-local to a single linked image. The same
	 *       event type in different binaries/modules (e.g. EXE vs DLL) is not
	 *       guaranteed to compare equal.
	 */
	template <typename T>
	struct TypeTag { static inline char value; };

	/// @brief Returns the identity token for canonical event type T (cv/ref stripped).
	template <typename T>
	inline constexpr TypeID get_type_id() noexcept {
		return &TypeTag<EventType<T>>::value;
	}

	/**
	 * @brief Type-erased event carrying a shared, immutable payload.
	 *
	 * Copying an envelope shares the payload (no payload copy). A default-constructed
	 * or moved-from envelope is invalid.
	 */
	class EventEnvelope {
		std::shared_ptr<const void> m_payload;
		TypeID m_type_id = 0;
		BandID m_band_id = 0;

	private:
		EventEnvelope(
			TypeID type_id, BandID band_id,
			std::shared_ptr<const void> payload
		) noexcept
			: m_payload(std::move(payload))
			, m_type_id(type_id)
			, m_band_id(band_id)
		{}

	public:
		EventEnvelope() = default;

		/**
		 * @brief Builds an envelope holding a decayed copy of @p event.
		 * @param band_id  Origin band id; let transceivers detect events
		 *                 delivered before a band hop (via band_id()).
		 * @param event  Event type (cv/ref stripped to EventType<T>).
		 */
		template <typename T> [[nodiscard]]
		static EventEnvelope make(BandID band_id, T event) {
			return EventEnvelope(get_type_id<T>(), band_id,
				std::make_shared<const EventType<T>>(std::move(event)));
		}

		/// @brief True if this envelope carries canonical event type T.
		template <typename T> [[nodiscard]]
		bool is_type() const noexcept { return m_type_id == get_type_id<T>(); }

		TypeID type_id() const noexcept { return m_type_id; }
		BandID band_id() const noexcept { return m_band_id; }

		/**
		 * @brief Returns a typed pointer to the payload, or nullptr if the type does
		 *        not match or the envelope is invalid.
		 * @note The pointer borrows the payload; it remains valid while this envelope
		 *       (or another copy sharing the same payload) is alive.
		 */
		template <typename T> [[nodiscard]]
		const EventType<T>* get_if() const & noexcept {
			return static_cast<const EventType<T>*>(
				is_type<T>() ? m_payload.get() : nullptr);
		}

		/// @brief Disallowed on temporaries; the returned pointer would dangle immediately.
		template <typename T>
		const EventType<T>* get_if() const && = delete;

		[[nodiscard]]
		bool is_valid() const noexcept { return m_payload != nullptr; }

		[[nodiscard]]
		explicit operator bool() const noexcept { return is_valid(); }
	};

	// Internal: mailbox/routing state shared by a Transceiver handle and RadioBand member lists.
	// Locking: mutex guards all fields; never hold it while acquiring a RadioBandContext mutex.
	struct TransceiverContext {
		Mutex mutex;
		BandID band_id = 0; // band this transceiver is currently tuned to (0 = never joined)
		std::queue<EventEnvelope> queue; // enqueued events, FIFO
		std::unordered_set<TypeID> subscriptions; // event types currently accepted
	};

	// Internal: band member list owned by one RadioBand; transceivers hold weak refs.
	// Locking: mutex guards members; never hold it across a TransceiverContext lock.
	struct RadioBandContext {
		using LiveCtx = std::shared_ptr<TransceiverContext>;
		using WeakCtx = std::weak_ptr<TransceiverContext>;

		Mutex mutex;
		std::vector<WeakCtx> members;

		/// @brief Stable identity for this band (never 0).
		const BandID band_id = []() noexcept {
			static std::atomic<BandID> next_id = 1;
			return next_id.fetch_add(1, std::memory_order::relaxed);
		}();

		/// @brief Registers @p transceiver if not already present.
		void add(const LiveCtx& transceiver) {
			std::scoped_lock lock(mutex);
			if (std::ranges::none_of(members, [&](const auto& member) noexcept {
				return member.lock() == transceiver; })) { members.push_back(transceiver); }
		}

		/// @brief Removes @p transceiver and prunes expired entries.
		void remove(const LiveCtx& transceiver) {
			std::scoped_lock lock(mutex);
			std::erase_if(members, [&](const auto& member) {
				auto entry = member.lock();
				return !entry || entry == transceiver;
			});
		}

		/**
		 * @brief Enqueues @p event for members tuned to this band and subscribed to T.
		 * @return Number of mailboxes that accepted the event.
		 * @note Delivery is evaluated at enqueue time; a member that has left this band
		 *       is skipped. Enqueued events are not revoked by later rebind/orphaning.
		 */
		template <typename T>
		std::size_t publish(T event) {
			std::vector<LiveCtx> candidates;
			{
				std::scoped_lock lock(mutex);
				candidates.reserve(members.size());

				for (const auto& member : members) {
					if (auto transceiver = member.lock()) {
						candidates.push_back(std::move(transceiver));
					}
				}
			}

			if (candidates.empty()) { return 0; }
			auto envelope = EventEnvelope::make(band_id, std::move(event));
			auto accepted = 0u;

			const auto id = radio_detail::get_type_id<T>();

			for (auto& transceiver : candidates) {
				std::scoped_lock lock(transceiver->mutex);
				// transceiver tuned to different radio band since snapshot
				if (transceiver->band_id != band_id) { continue; }

				if (transceiver->subscriptions.contains(id)) {
					transceiver->queue.push(envelope);
					++accepted;
				}
			}
			return accepted;
		}
	};
}

/*==================================================================*/

class Transceiver;

/**
 * @brief A transmission domain for a group of transceivers.
 *
 * A RadioBand's lifetime defines the band's lifetime. Destroying a RadioBand (or
 * move-assigning over it) orphans transceivers currently tuned to it.
 * A moved-from RadioBand is inert.
 *
 * RadioBands are independent; use separate RadioBands to scope event traffic.
 */
class RadioBand {
	using RadioBandContext = radio_detail::RadioBandContext;

	std::shared_ptr<RadioBandContext> m_context;

	friend class ::Transceiver;

public:
	RadioBand() : m_context(std::make_shared<RadioBandContext>()) {}

	RadioBand(RadioBand&&) noexcept = default;
	RadioBand& operator=(RadioBand&&) noexcept = default;
	RadioBand(const RadioBand&) = delete;
	RadioBand& operator=(const RadioBand&) = delete;

	/// @brief Process-wide default band, created on first use. Opt in explicitly.
	static const RadioBand& global() {
		static RadioBand global_band;
		return global_band;
	}
};

/**
 * @brief Handle for subscribing to, publishing, and receiving events on a RadioBand.
 *
 * A transceiver can be unbound, joined to a live band, or orphaned (its band
 * was destroyed). Unbound/orphaned transceivers do not accept new deliveries,
 * but events already in the mailbox remain available to poll()/clear().
 *
 * Subscriptions belong to the transceiver and are kept across join() and
 * orphaning.
 *
 * Threading:
 * - Owner thread only: construct, destroy, move, swap, and join(). These must
 *   not race with any other access to the same handle; gate them explicitly when
 *   the handle is shared across threads.
 * - Concurrent use: listen/deafen/deafen_all/fire/poll/clear/empty/size/band_id/
 *   orphaned are safe to call from other threads while the handle stays alive and
 *   its binding is stable. Mailbox/subscription access is synchronized internally.
 * - Concurrent poll() calls are safe but compete for queued events.
 *
 * A moved-from handle is inert (operations become no-ops / default results).
 */
class Transceiver {
	using RadioBandContext   = radio_detail::RadioBandContext;
	using TransceiverContext = radio_detail::TransceiverContext;

	std::weak_ptr<RadioBandContext> m_band;
	std::shared_ptr<TransceiverContext> m_context;

public:
	using EventEnvelope = radio_detail::EventEnvelope;
	using BandID        = radio_detail::BandID;

	/// @brief Constructs an unbound transceiver (no band, empty mailbox/subscriptions).
	Transceiver() : m_context(std::make_shared<radio_detail::TransceiverContext>()) {}

	/// @brief Constructs a transceiver and joins @p band. Remains unbound if join fails.
	explicit Transceiver(const RadioBand& band) noexcept : Transceiver() { (void) join(band); }
	/// @brief A temporary band object would die immediately
	Transceiver(RadioBand&&) = delete;

	Transceiver(const Transceiver&) = delete;
	Transceiver(Transceiver&&) = default;

	/// @brief Swaps handle bindings. Not safe to race with any other use of either handle.
	friend void swap(Transceiver& a, Transceiver& b) noexcept {
		std::swap(a.m_band, b.m_band);
		std::swap(a.m_context, b.m_context);
	}

	Transceiver& operator=(const Transceiver&) = delete;
	/// @brief Replaces this handle by move; the previous binding/subscriptions are released.
	Transceiver& operator=(Transceiver&& other) noexcept {
		Transceiver tmp(std::move(other));
		swap(*this, tmp);
		return *this;
	}

	/// @brief Unsubscribes and detaches from the current band, if any.
	~Transceiver() {
		if (m_context) {
			std::scoped_lock lock(m_context->mutex);
			// in-flight deliveries now skip us
			m_context->subscriptions.clear();
		}
		if (auto band = m_band.lock()) {
			band->remove(m_context);
		}
	}

	/// @brief Subscribes this transceiver to event types T...
	template <typename... T>
	void listen() {
		if (!m_context) { return; }
		std::scoped_lock lock(m_context->mutex);
		(m_context->subscriptions.insert(radio_detail::get_type_id<T>()), ...);
	}

	/// @brief Unsubscribes this transceiver from event types T...
	template <typename... T>
	void deafen() {
		if (!m_context) { return; }
		std::scoped_lock lock(m_context->mutex);
		(m_context->subscriptions.erase(radio_detail::get_type_id<T>()), ...);
	}

	/// @brief Clears all subscriptions. In-flight publishes that already passed the
	///        subscription check may still enqueue; future publishes will not.
	void deafen_all() {
		if (!m_context) { return; }
		std::scoped_lock lock(m_context->mutex);
		m_context->subscriptions.clear();
	}

	/**
	 * @brief Publishes @p event to subscribed transceivers on the current band (including self).
	 * @return Number of mailboxes that accepted the event (0 if not joined to a live band).
	 */
	template<class T>
	std::size_t fire(T event) {
		auto band = m_band.lock();
		if (!band) { return 0; }
		return band->publish(std::move(event));
	}

	/**
	 * @brief Joins @p band. Leaves the current binding unchanged on failure.
	 * @return true on success, false if @p band is not joinable.
	 */
	[[nodiscard]]
	bool join(const RadioBand& band) { return bind_context(band.m_context); }
	bool join(RadioBand&&) = delete;

	/**
	 * @brief Joins the same band as @p other.
	 * @return true on success, false if @p other has no joinable live band.
	 */
	[[nodiscard]]
	bool join(const Transceiver& other) { return bind_context(other.m_band.lock()); }

	/// @brief True if not currently joined to a live band (may change immediately).
	[[nodiscard]]
	bool orphaned() const noexcept { return m_band.expired(); }

	/**
	 * @brief Removes and returns the next queued event, or an invalid envelope if none.
	 * @note Events already enqueued remain available after orphaning or joining another band.
	 */
	[[nodiscard]]
	EventEnvelope poll() noexcept {
		if (!m_context) { return {}; }
		std::scoped_lock lock(m_context->mutex);
		if (m_context->queue.empty()) { return {}; }

		EventEnvelope event = std::move(
			m_context->queue.front());
		m_context->queue.pop();
		return event;
	}

	/// @brief Discards all queued events. Payload destructors run after releasing the mailbox lock.
	void clear() {
		if (!m_context) { return; }
		auto discarded = decltype(m_context->queue){};
		{
			std::scoped_lock lock(m_context->mutex);
			discarded.swap(m_context->queue);
		}
	}

	/**
	 * @brief RadioBand id this handle is tuned to; 0 if never joined/moved-from.
	 * @note A non-zero id does NOT imply the band is still alive; see orphaned().
	 */
	[[nodiscard]]
	BandID band_id() const {
		if (!m_context) { return 0; }
		std::scoped_lock lock(m_context->mutex);
		return m_context->band_id;
	}

	/// @brief True if the mailbox contains no queued events.
	[[nodiscard]]
	bool empty() const {
		if (!m_context) { return true; }
		std::scoped_lock lock(m_context->mutex);
		return m_context->queue.empty();
	}

	/// @brief Number of queued events.
	[[nodiscard]]
	std::size_t size() const {
		if (!m_context) { return 0; }
		std::scoped_lock lock(m_context->mutex);
		return m_context->queue.size();
	}

private:
	// Internal invariant: a transceiver must be present in a radio band's member
	// list whenever its band_id names that band. Order matters:
	//   1. add to next      (present in both; band_id still names prev)
	//   2. store band_id    (linearization point; enqueue checks see the new band)
	//   3. remove from prev (present only in next)
	// This makes join gapless for the tuned band; events straddling step 2 may be
	// treated as pre-join (next) or post-leave (prev).
	bool bind_context(std::shared_ptr<RadioBandContext> next_context) {
		if (!m_context || !next_context) { return false; }

		auto prev_context = m_band.lock();
		if (prev_context == next_context) { return true; }

		next_context->add(m_context);
		{
			std::scoped_lock lock(m_context->mutex);
			m_context->band_id = next_context->band_id;
		}
		m_band = next_context;

		if (prev_context) {
			prev_context->remove(m_context);
		}

		return true;
	}
};
