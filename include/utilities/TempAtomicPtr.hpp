/*
	This Source Code Form is subject to the terms of the Mozilla Public
	License, v. 2.0. If a copy of the MPL was not distributed with this
	file, You can obtain one at http://mozilla.org/MPL/2.0/.
*/

#pragma once

#include "AtomicOrderPairPolicy.hpp"

#include <type_traits>

/*==================================================================*/

/**
 * @brief Provides temporary, locally mutable access to an atomic scalar value.
 *
 * @desc Loads the value of a referenced std::atomic<T> upon construction,
 * stores it locally, and publishes the local value back to the atomic upon
 * destruction.
 *
 * The local copy can be modified freely through the provided pointer
 * operators without requiring atomic operations.
 *
 * @tparam T     Scalar value type.
 * @tparam Token Memory-order policy token, interpreted by AtomicOrderPairPolicy.
 *
 * @note This class is non-copyable and does not provide atomic RMW semantics.
 *       Modifications made to the referenced atomic by other threads during
 *       this object's lifetime may be overwritten when the local value is published.
 *
 * @note The referenced atomic must outlive this object.
 * @warning The local value is not synchronized for concurrent access.
 */
template <typename T, std::memory_order Token = std::memory_order::relaxed>
	requires (std::is_scalar_v<T>)
class TempAtomicPtr {
	using OrderPair = AtomicOrderPairPolicy<Token>;

	std::atomic<T>& m_src;
	T m_value;

public:
	explicit TempAtomicPtr(std::atomic<T>& src) noexcept
		: m_src(src), m_value(src.load(OrderPair::load))
	{}

	~TempAtomicPtr() noexcept { m_src.store(m_value, OrderPair::store); }

	TempAtomicPtr(const TempAtomicPtr&) = delete;
	TempAtomicPtr& operator=(const TempAtomicPtr&) = delete;
	TempAtomicPtr(TempAtomicPtr&&) = delete;
	TempAtomicPtr& operator=(TempAtomicPtr&&) = delete;

	operator T*()  noexcept { return &m_value; }
	T* operator&() noexcept { return &m_value; }
};
