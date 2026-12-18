/*
	This Source Code Form is subject to the terms of the Mozilla Public
	License, v. 2.0. If a copy of the MPL was not distributed with this
	file, You can obtain one at http://mozilla.org/MPL/2.0/.
*/

#pragma once

/*==================================================================*/

union SDL_Event;

template <typename T>
struct SDL_Deleter;

#include <memory>

template <typename T>
using SDL_Unique = std::unique_ptr<T, SDL_Deleter<T>>;

template <typename T>
using SDL_Shared = std::shared_ptr<T>;

template <typename T>
using SDL_Weak = std::weak_ptr<T>;

/*==================================================================*/

struct SDL_Window;
template <> struct SDL_Deleter<SDL_Window>
	{ void operator()(SDL_Window*) const noexcept; };

struct SDL_Renderer;
template <> struct SDL_Deleter<SDL_Renderer>
	{ void operator()(SDL_Renderer*) const noexcept; };

struct SDL_Texture;
template <> struct SDL_Deleter<SDL_Texture>
	{ void operator()(SDL_Texture*) const noexcept; };

struct SDL_Surface;
template <> struct SDL_Deleter<SDL_Surface>
	{ void operator()(SDL_Surface*) const noexcept; };

struct SDL_AudioStream;
template <> struct SDL_Deleter<SDL_AudioStream>
	{ void operator()(SDL_AudioStream*) const noexcept; };

using SDL_DisplayID     = unsigned;
using SDL_WindowID      = unsigned;
using SDL_AudioDeviceID = unsigned;
using SDL_JoystickID    = unsigned;
template <> struct SDL_Deleter<unsigned>
	{ void operator()(unsigned*) const noexcept; };

template <> struct SDL_Deleter<char>
	{ void operator()(char*) const noexcept; };

template <> struct SDL_Deleter<const char>
	{ void operator()(const char*) const noexcept; };

/*==================================================================*/

namespace sdl {
	/// @brief Adopts an existing SDL resource into unique ownership.
	template <typename T>
	[[nodiscard]] auto make_unique(T* ptr) noexcept \
		{ return SDL_Unique<T>(ptr); }

	/// @brief Adopts an existing SDL resource into shared ownership.
	/// @note Allocates a separate control block; does not construct or allocate T.
	template <typename T>
	[[nodiscard]] auto make_shared(T* ptr) noexcept \
		{ return SDL_Shared<T>(ptr, SDL_Deleter<T>()); }
}

/*==================================================================*/

/// @brief Opaque RAII wrapper around SDL_Unique that encapsulates its
/// destruction requirements, allowing ownership of incomplete SDL types
/// without exposing their destruction dependencies to consuming headers.
template <typename T>
class SDL_OpaqueUnique {
	SDL_Unique<T> m_ptr;

public:
	constexpr SDL_OpaqueUnique() = default;
	explicit SDL_OpaqueUnique(T* ptr) noexcept : m_ptr(ptr) {}

	~SDL_OpaqueUnique() noexcept;

	constexpr operator bool() const noexcept { return bool(m_ptr); }
	constexpr operator T* ()  const noexcept { return m_ptr.get(); }

	T* get()        const noexcept { return m_ptr.get(); }
	T* operator->() const noexcept { return m_ptr.get(); }
	T& operator*()  const noexcept { return *m_ptr; }
};
