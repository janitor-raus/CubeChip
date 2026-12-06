/*
	This Source Code Form is subject to the terms of the Mozilla Public
	License, v. 2.0. If a copy of the MPL was not distributed with this
	file, You can obtain one at http://mozilla.org/MPL/2.0/.
*/

#include "IFamily_BYTEPUSHER.hpp"

#ifdef ENABLE_BYTEPUSHER_SYSTEM

#include "BasicLogger.hpp"
#include "BasicInput.hpp"
#include "SimpleFileIO.hpp"

/*==================================================================*/

IFamily_BYTEPUSHER::IFamily_BYTEPUSHER(std::size_t W, std::size_t H) noexcept
	: ISystemEmu(family_pretty_name)
	, m_display_window({ "Display", make_system_id(instance_id, "display") })
	, m_display_device(W, H)
{
	prepare_user_interface();
	load_preset_binds();
}

void IFamily_BYTEPUSHER::initialize_family() noexcept {
	if (calc_file_image_sha1()) {
		if (auto* path = add_system_path("savestate", family_name)) {
			m_savestate_path = *path / m_file_sha1_hash;
		} else {
			blog.error("Unable to create savestate directory for system '{}', "
				"savestates will be unavailable!", family_pretty_name);
		}
	}

	m_audio_mixer.device.set_push_rate(*base_system_framerate);
	m_display_device.metadata().edit([&](auto& meta) noexcept {
		meta.texture_tint = c_bit_colors[0];
		meta.enabled = true;
	});
}

void IFamily_BYTEPUSHER::reset_family_data() noexcept {
	m_display_device.metadata().edit([&](auto& meta) noexcept {
		meta.texture_tint = c_bit_colors[0];
		meta.enabled = true;
	});
}

/*==================================================================*/

void IFamily_BYTEPUSHER::main_system_loop() {
	if (has_cached_system_state(EmuState::ANY_PAUSE)) {
		push_audio_data();
		return;
	}

	handle_cycle_loop();
	push_audio_data();
	push_video_data();
	create_statistics_data();
}

void IFamily_BYTEPUSHER::load_preset_binds() noexcept {
	static constexpr auto _ = SDL_SCANCODE_UNKNOWN;
	static constexpr SimpleKeyMapping default_key_mappings[]{
		{0x1, KEY(1), _}, {0x2, KEY(2), _}, {0x3, KEY(3), _}, {0xC, KEY(4), _},
		{0x4, KEY(Q), _}, {0x5, KEY(W), _}, {0x6, KEY(E), _}, {0xD, KEY(R), _},
		{0x7, KEY(A), _}, {0x8, KEY(S), _}, {0x9, KEY(D), _}, {0xE, KEY(F), _},
		{0xA, KEY(Z), _}, {0x0, KEY(X), _}, {0xB, KEY(C), _}, {0xF, KEY(V), _},
	};

	load_custom_binds(std::span(default_key_mappings));
}

u32  IFamily_BYTEPUSHER::get_key_states() noexcept {
	auto key_states = 0u;

	m_input.advance_state();

	for (const auto& mapping : m_custom_binds) {
		if (m_input.is_held(mapping.key) || m_input.is_held(mapping.alt)) {
			key_states |= 1 << mapping.idx;
		}
	}

	return key_states;
}

#endif
