/*
	This Source Code Form is subject to the terms of the Mozilla Public
	License, v. 2.0. If a copy of the MPL was not distributed with this
	file, You can obtain one at http://mozilla.org/MPL/2.0/.
*/

#pragma once

#include "Macros.hpp"
#include "TempAtomicPtr.hpp"

#include <algorithm>
#include <concepts>

/*==================================================================*/

/**
 * @brief A value constrained to a compile-time-defined range.
 *
 * Maintains an underlying value within the inclusive [min..max] range.
 * Values supplied through the constructor or arithmetic operators are
 * clamped to the defined bounds.
 *
 * Provides compile-time access to the default value and bounds through
 * the static members 'def', 'min', and 'max'.
 *
 * @tparam Def Default value.
 * @tparam Min Inclusive lower bound.
 * @tparam Max Inclusive upper bound.
 *
 * @note Def must lie within [Min..Max], and Min must be less than Max.
 *
 * @warning Direct access through operator*() and operator->() bypasses
 *          bounds checking. Modifications made through these operators
 *          are not automatically clamped.
 *
 * @warning Arithmetic operations do not provide comprehensive overflow
 *          protection. Signed integer overflow, division by zero, and
 *          out-of-range floating-point conversions may result in
 *          undefined behavior.
 */
template <auto Def, auto Min, auto Max> requires (
	std::convertible_to<decltype(Min), decltype(Def)> &&
	std::convertible_to<decltype(Max), decltype(Def)>
) class BoundedParam {
	static_assert(static_cast<decltype(Def)>(Min) < static_cast<decltype(Def)>(Max),
		"Min value is not lesser than Max value");
	static_assert(Def >= static_cast<decltype(Def)>(Min) && Def <= static_cast<decltype(Def)>(Max),
		"Def value is not within [Min..Max] bounds");

	using self = BoundedParam;
	using T = decltype(Def);
	T value;

	static CONSTEXPR_MATH T clamp(T x) noexcept {
		if constexpr (std::is_floating_point_v<T>) {
			if (!std::isfinite(x)) {
				return std::signbit(x) ? min : max;
			}
		}
		return std::clamp(x, T(Min), T(Max));
	}

public:
	static constexpr T def = T(Def);
	static constexpr T min = T(Min);
	static constexpr T max = T(Max);

	BoundedParam() noexcept : value(Def) {}

	template <typename U> requires (std::convertible_to<U, T>)
	BoundedParam(U x) noexcept : value(clamp(T(x))) {}

	constexpr T get() const noexcept { return value; }

	template <typename U> requires std::convertible_to<U, T>
	void set(U x) noexcept { value = clamp(T(x)); }

	// Escape hatch to access the underlying object directly.
	// Use with caution, as it bypasses the bounds checking!
	constexpr T& operator*()  noexcept { return  value; }

	// Escape hatch to access the underlying object directly.
	// Use with caution, as it bypasses the bounds checking!
	constexpr T* operator->() noexcept { return &value; }

	// Escape hatch to access the underlying object directly.
	// Use with caution, as it bypasses the bounds checking!
	constexpr const T& operator*()  const noexcept { return  value; }

	// Escape hatch to access the underlying object directly.
	// Use with caution, as it bypasses the bounds checking!
	constexpr const T* operator->() const noexcept { return &value; }

	constexpr operator T() const noexcept { return value; }

	/*==================================================================*/

	template <typename U> requires (std::convertible_to<U, T>)
	constexpr self& operator+=(U x) noexcept {
		value = clamp(T(value + x)); return *this;
	}

	template <typename U> requires (std::convertible_to<U, T>)
	constexpr self& operator-=(U x) noexcept {
		value = clamp(T(value - x)); return *this;
	}

	template <typename U> requires (std::convertible_to<U, T>)
	constexpr self& operator*=(U x) noexcept {
		value = clamp(T(value * x)); return *this;
	}

	template <typename U> requires (std::convertible_to<U, T>)
	constexpr self& operator/=(U x) {
		value = clamp(T(value / x)); return *this;
	}
};

/*==================================================================*/

/**
 * @brief An atomic value constrained to a compile-time-defined range.
 *
 * Maintains an atomic underlying value within the inclusive [min..max]
 * range. Values supplied through the constructor, assignment operator,
 * or arithmetic operators are clamped to the defined bounds.
 *
 * Provides compile-time access to the default value and bounds through
 * the static members 'def', 'min', and 'max'.
 *
 * @tparam Def   Default value.
 * @tparam Min   Inclusive lower bound.
 * @tparam Max   Inclusive upper bound.
 * @tparam Token Memory-order policy token, interpreted by
 *               AtomicOrderPairPolicy.
 *
 * @note Def must lie within [Min..Max], and Min must be less than Max.
 *
 * @note Copy construction and assignment transfer the contained value
 *       through atomic load and store operations.
 *
 * @note Compound arithmetic operators perform separate atomic load
 *       and store operations and are therefore not atomic read-modify-write
 *       operations. Concurrent modifications may be overwritten.
 *
 * @warning Direct access through operator*() and operator->() bypasses
 *          bounds checking. Direct atomic modifications are not
 *          automatically clamped.
 *
 * @warning Arithmetic operations do not provide comprehensive overflow
 *          protection. Signed integer overflow, division by zero, and
 *          out-of-range floating-point conversions may result in
 *          undefined behavior.
 */
template <
	auto Def, auto Min, auto Max,
	std::memory_order Token = std::memory_order::relaxed
> requires (
	std::convertible_to<decltype(Min), decltype(Def)> &&
	std::convertible_to<decltype(Max), decltype(Def)>
) class AtomicBoundedParam {
	static_assert(static_cast<decltype(Def)>(Min) < static_cast<decltype(Def)>(Max),
		"Min value is not lesser than Max value");
	static_assert(Def >= static_cast<decltype(Def)>(Min) && Def <= static_cast<decltype(Def)>(Max),
		"Def value is not within [Min..Max] bounds");

	using PairOrder = AtomicOrderPairPolicy<Token>;
	using self = AtomicBoundedParam;

	using value_type = decltype(Def);
	using T = value_type;
	std::atomic<T> value;

	static CONSTEXPR_MATH T clamp(T x) noexcept {
		if constexpr (std::is_floating_point_v<T>) {
			if (!std::isfinite(x)) {
				return std::signbit(x) ? min : max;
			}
		}
		return std::clamp(x, T(Min), T(Max));
	}

	template <typename F>
	void update(F&& fn) noexcept {
		auto old = value.load(PairOrder::load);

		while (!value.compare_exchange_weak(
			old, clamp(fn(old)),
			PairOrder::cas_success,
			PairOrder::cas_failure
		)) {}
	}

public:
	T get() const noexcept { return value.load(PairOrder::load); }

	template <typename U> requires std::convertible_to<U, T>
	void set(U x) noexcept { value.store(clamp(T(x)), PairOrder::store); }

public:
	static constexpr T def = T(Def);
	static constexpr T min = T(Min);
	static constexpr T max = T(Max);

	AtomicBoundedParam() noexcept : value(Def) {}

	template <typename U> requires (std::convertible_to<U, T>)
	AtomicBoundedParam(U x) noexcept : value(clamp(T(x))) {}

	AtomicBoundedParam(const self& other) noexcept : value(other.get()) {}

	self& operator=(const self& other) noexcept {
		if (this != &other) { set(other.get()); }
		return *this;
	}

public:
	// Escape hatch to access the underlying object directly.
	// Use with caution, as it bypasses the bounds checking!
	std::atomic<T>& operator*()  noexcept { return value; }

	// Escape hatch to access the underlying object directly.
	// Use with caution, as it bypasses the bounds checking!
	std::atomic<T>* operator->() noexcept { return &value; }

	// Escape hatch to access the underlying object directly.
	// Use with caution, as it bypasses the bounds checking!
	const std::atomic<T>& operator*()  const noexcept { return value; }

	// Escape hatch to access the underlying object directly.
	// Use with caution, as it bypasses the bounds checking!
	const std::atomic<T>* operator->() const noexcept { return &value; }

	operator T() const noexcept { return get(); }

	template <typename U> requires std::convertible_to<U, T>
	self& operator=(U x) noexcept { set(T(x)); return *this; }
	template <typename U> requires std::convertible_to<U, T>
	self& operator+=(U x) noexcept { update([x](T old) noexcept { return old + T(x); }); return *this; }
	template <typename U> requires std::convertible_to<U, T>
	self& operator-=(U x) noexcept { update([x](T old) noexcept { return old - T(x); }); return *this; }
	template <typename U> requires std::convertible_to<U, T>
	self& operator*=(U x) noexcept { update([x](T old) noexcept { return old * T(x); }); return *this; }
	template <typename U> requires std::convertible_to<U, T>
	self& operator/=(U x) noexcept { update([x](T old) noexcept { return old / T(x); }); return *this; }
};
