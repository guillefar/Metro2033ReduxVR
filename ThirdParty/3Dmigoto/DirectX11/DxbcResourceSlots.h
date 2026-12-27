#pragma once
// Next-Gen shaders ship without RDEF, so reflection succeeds with an empty
// resource list. The executable declarations are always present: read those.
#include <cstdint>
#include <cstring>

namespace DxbcResourceSlots {
struct Slots { uint32_t textures = 0, constantBuffers = 0; };

// False when the container is not understood; callers must then be conservative.
inline bool Read(const void *bytecode, size_t length, Slots &out)
{
	out = {};
	const auto *bytes = static_cast<const uint8_t *>(bytecode);
	const auto u32 = [bytes](size_t at) { uint32_t v; std::memcpy(&v, bytes + at, 4); return v; };
	if (!bytes || length < 32 || std::memcmp(bytes, "DXBC", 4)) return false;
	const uint32_t chunks = u32(28);
	if (chunks > 64 || length < 32 + size_t(chunks) * 4) return false;
	for (uint32_t c = 0; c < chunks; ++c) {
		const size_t at = u32(32 + size_t(c) * 4);
		if (at > length || length - at < 8) return false;
		if (std::memcmp(bytes + at, "SHEX", 4) && std::memcmp(bytes + at, "SHDR", 4)) continue;
		const size_t size = u32(at + 4), code = at + 8;
		if (size < 8 || size > length - code) return false;
		const size_t words = u32(code + 4);
		if (words < 2 || words > size / 4) return false;
		for (size_t i = 2; i < words;) {
			const uint32_t token = u32(code + i * 4), opcode = token & 0x7FF;
			size_t count = (token >> 24) & 0x7F;
			if (opcode == 53) { // custom data carries its own length
				if (i + 1 >= words) return false;
				count = u32(code + i * 4 + 4);
			}
			if (!count || count > words - i) return false;
			const bool resource = opcode == 88 || opcode == 161 || opcode == 162; // typed, raw, structured
			if (resource || opcode == 89) {
				if (count < 3) return false;
				const uint32_t slot = u32(code + i * 4 + 8);
				if (slot < 32) (resource ? out.textures : out.constantBuffers) |= 1u << slot;
			}
			i += count;
		}
		return true;
	}
	return false;
}
}
