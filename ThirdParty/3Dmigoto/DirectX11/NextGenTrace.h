#pragma once
// F4 diagnostic: one text line per draw, clear, copy, query and predicate of the
// frames that are also saved as images. Comparing a good frame with a bad one
// shows which mesh was not submitted, or which state changed.
#include "NextGenImage.h"
#include <string>

namespace NextGenTrace {
struct State { bool active = false; int set = 0, frame = 0; std::string text; };
inline State &Get() { static State state; return state; }
inline bool Active() { return Get().active; }

inline void Line(const char *format, ...)
{
	State &state = Get();
	if (state.text.size() > 64u * 1024u * 1024u) return;
	char line[512];
	va_list args;
	va_start(args, format);
	const int length = _vsnprintf_s(line, sizeof(line), _TRUNCATE, format, args);
	va_end(args);
	state.text.append(line, length < 0 ? strlen(line) : size_t(length));
}

// Present boundary: saves the frame that ended and opens the next one.
inline void Frame(bool next, int set, int frame)
{
	State &state = Get();
	if (state.active) {
		char name[64];
		sprintf_s(name, "vr_draws_%d_%d.txt", state.set, state.frame);
		FILE *file = nullptr;
		if (fopen_s(&file, name, "wb") == 0 && file) {
			fwrite(state.text.data(), 1, state.text.size(), file);
			fclose(file);
		}
		state.text.clear();
	}
	state.active = next;
	state.set = set;
	state.frame = frame;
}

inline unsigned Hash(const void *data, size_t bytes)
{
	unsigned hash = 2166136261u;
	for (size_t i = 0; i < bytes; ++i) hash = (hash ^ static_cast<const unsigned char *>(data)[i]) * 16777619u;
	return hash;
}
}
