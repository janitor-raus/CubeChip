/*
	This Source Code Form is subject to the terms of the Mozilla Public
	License, v. 2.0. If a copy of the MPL was not distributed with this
	file, You can obtain one at http://mozilla.org/MPL/2.0/.
*/

#pragma once

/*==================================================================*/

#ifdef __cpp_lib_hardware_interference_size
#  include <new>
	constexpr static auto HDIS = std::hardware_destructive_interference_size;
	constexpr static auto HCIS = std::hardware_constructive_interference_size;
#else
#  ifdef _MSC_VER
#    pragma message("HDIS/HCIS: 'std::hardware_*_interference_size' unavailable, defaulting to '64'")
#  else
#    warning "HDIS/HCIS: 'std::hardware_*_interference_size' unavailable, defaulting to '64'"
#  endif
#  include <cstddef>
	constexpr static auto HDIS = std::size_t(64);
	constexpr static auto HCIS = std::size_t(64);
#endif
