/*
	This Source Code Form is subject to the terms of the Mozilla Public
	License, v. 2.0. If a copy of the MPL was not distributed with this
	file, You can obtain one at http://mozilla.org/MPL/2.0/.
*/

#pragma once

/*==================================================================*/

#include <shared_mutex>
using SharedMutex = std::shared_mutex;

#ifdef _MSVC_STL_VERSION
	using Mutex = SharedMutex;
	static_assert(sizeof(Mutex) == 8, "MSVC STL std::shared_mutex layout "
		"has changed; please review whether the alias is still desirable!");
#else
	#include <mutex>
	using Mutex = std::mutex;
#endif
