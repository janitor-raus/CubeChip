/*
	This Source Code Form is subject to the terms of the Mozilla Public
	License, v. 2.0. If a copy of the MPL was not distributed with this
	file, You can obtain one at http://mozilla.org/MPL/2.0/.
*/

#pragma once

#include <atomic>

/*==================================================================*/

/**
 * @brief Derives compatible load and store memory orders from a single token.
 *        Provides a convenient way to specify a paired atomic memory-order
 *        policy using a single std::memory_order value.
 * @tparam Token Memory-order policy token:
 *         - relaxed: 'relaxed' load and store.
 *         - acq_rel: 'acquire' load and 'release' store.
 *         - seq_cst: sequentially consistent load and store.
 * @note Only 'relaxed', 'acq_rel', and 'seq_cst' are accepted.
 * @var load Memory order to use for atomic load operations.
 * @var store Memory order to use for atomic store operations.
*/
template <std::memory_order Token>
struct AtomicOrderPairPolicy {
	static_assert(
		Token == std::memory_order::relaxed ||
		Token == std::memory_order::acq_rel ||
		Token == std::memory_order::seq_cst,
		"AtomicOrderPairPolicy: Invalid memory order Token"
	);

	static constexpr auto load = Token == std::memory_order::acq_rel
		? std::memory_order::acquire : Token;
	static constexpr auto store = Token == std::memory_order::acq_rel
		? std::memory_order::release : Token;

	static constexpr auto cas_success = Token;
	static constexpr auto cas_failure = Token == std::memory_order::acq_rel
		? std::memory_order::acquire : Token;
};
