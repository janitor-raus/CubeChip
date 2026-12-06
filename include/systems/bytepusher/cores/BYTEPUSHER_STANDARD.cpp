/*
	This Source Code Form is subject to the terms of the Mozilla Public
	License, v. 2.0. If a copy of the MPL was not distributed with this
	file, You can obtain one at http://mozilla.org/MPL/2.0/.
*/

#include "BYTEPUSHER_STANDARD.hpp"
#if defined(ENABLE_BYTEPUSHER_SYSTEM) && defined(ENABLE_BYTEPUSHER_STANDARD)

#include "AssignCast.hpp"
#include "CoreRegistry.inl"

REGISTER_SYSTEM_CORE(BYTEPUSHER_STANDARD)

/*==================================================================*/

void BYTEPUSHER_STANDARD::initialize_system() noexcept {
	copy_file_image_to(m_memory, 0);

	base_system_framerate = c_sys_refresh_rate;

	auto out_freq = c_sys_refresh_rate * c_sys_audio_sample_total;
	m_audio_mixer.device.init_stream(C1_0, s32(out_freq));
	m_audio_mixer.device.resume();

	m_memory_editor.set_memory_range(m_memory.data(), m_memory.size());

	m_display_device.metadata().edit([](auto& meta) noexcept {
		meta.minimum_zoom = 2;
		meta.inner_margin = 4;
	});
}

void BYTEPUSHER_STANDARD::reset_system_data() noexcept {
	m_memory.clear();
	copy_file_image_to(m_memory, 0);
}

/*==================================================================*/

void BYTEPUSHER_STANDARD::handle_cycle_loop() noexcept {
	const auto input_states = get_key_states();
	/***/ auto prog_pointer = get_program_counter();

	::assign_cast(m_memory[0], input_states >> 0x8);
	::assign_cast(m_memory[1], input_states & 0xFF);

	for (auto cycle_count = 0u; cycle_count < c_sys_standard_cpf; ++cycle_count) {
		m_memory[read_data<ByteSpan::TRIPLE>(prog_pointer + 3)] =
		m_memory[read_data<ByteSpan::TRIPLE>(prog_pointer + 0)];
		prog_pointer = read_data<ByteSpan::TRIPLE>(prog_pointer + 6);
	}
}

void BYTEPUSHER_STANDARD::push_audio_data() noexcept {
	m_audio_mixer.device.set_push_rate(get_real_system_framerate());
	m_audio_mixer.device.set_freq_ratio(framerate_multiplier.get());
	m_audio_mixer.silence_if(has_cached_system_state(EmuState::ANY_PAUSE));
	m_audio_mixer.mix_tracks(
		MixerTrack(VOICE::ID_0, [&](auto buffer, auto&) noexcept {
			const auto* data_start = m_memory.data()
				+ (read_data<ByteSpan::DOUBLE>(6) << 8);

			const auto* data_end = data_start
				+ c_sys_audio_sample_total;

			std::transform(EXEC_POLICY(unseq)
				data_start, data_end, buffer.begin(),
				[](const auto sample) noexcept {
					return s8(sample) * (0.5f / 127.0f);
				}
			);
		}, WaveType::Sine)
	);
}

void BYTEPUSHER_STANDARD::push_video_data() noexcept {
	m_display_device.swapchain().acquire([&](auto& frame) noexcept {
		frame.metadata = m_display_device.metadata().copy();
		frame.copy_from(&m_memory[read_data<ByteSpan::SINGLE>(5) << 16],
			c_sys_screen_W * c_sys_screen_H,
			[](const auto pixel) noexcept { return c_bit_colors[pixel]; }
		);
	});
}

#endif
