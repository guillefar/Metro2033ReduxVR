#pragma once
// Metro Next-Gen (2033 Redux 1.0.0.4 and Last Light Redux use one identical
// executable). Every hard-coded address in this project belongs to the Legacy
// executable, so on Next-Gen the legacy code is given an empty image instead of
// the real one: byte guards fail, native pointers read as null, and no legacy
// hook can land in unrelated code. Ported code must use NextGen::Image().
#include <Windows.h>
#include <cstdint>
#include <cstdarg>
#include <cstdio>

namespace NextGen {
constexpr DWORD kTimeStamp = 0x6ADB4A67, kImageSize = 0x15A9000;
constexpr SIZE_T kLegacyImageSize = 0x13CA000;

// Verified against the decrypted Last Light image, see Tools/nextgen.
namespace Rva {
constexpr DWORD FrontEndManager = 0xFBD7A8;   // legacy D01E50
constexpr DWORD FrontEndModeSetter = 0x208A50; // legacy 21ACF0, vtable +128
constexpr DWORD SizeSelector = 0x828970;
constexpr DWORD SizeSelectorReturnA = 0x82743A, SizeSelectorReturnB = 0x826DDF;
constexpr DWORD BaseCanvas = 0xFBDF38;        // width, height
constexpr DWORD FullCanvas = 0xFBDF30;        // width, height
constexpr DWORD RenderOptions = 0xFD6D70;     // pointer, +14 is r_upscaler_type
constexpr DWORD MotionBlur = 0xFD6D58;        // live copy of r_blur_level (FBD8E4)
constexpr DWORD ScreenSpaceGI = 0xF55D48;     // r_ssgi, tested every frame
constexpr DWORD UpscalerMode = 0xFD6D50;      // 0 FXAA, 1 TSR, 2 DLSS, 3 FSR
}

inline BYTE *Detect()
{
	auto *image = reinterpret_cast<BYTE *>(GetModuleHandleW(nullptr));
	if (!image) return nullptr;
	const auto *dos = reinterpret_cast<const IMAGE_DOS_HEADER *>(image);
	if (dos->e_magic != IMAGE_DOS_SIGNATURE) return nullptr;
	const auto *nt = reinterpret_cast<const IMAGE_NT_HEADERS64 *>(image + dos->e_lfanew);
	return nt->Signature == IMAGE_NT_SIGNATURE && nt->FileHeader.TimeDateStamp == kTimeStamp
		&& nt->OptionalHeader.SizeOfImage == kImageSize ? image : nullptr;
}
// The real executable, or null when this process is not Next-Gen.
inline BYTE *Image()
{
	static BYTE *const image = Detect();
	return image;
}
inline bool Active() { return Image() != nullptr; }

// F6 compares with and without HackerContext::RefreshEarlyObject. On by default.
inline volatile LONG &RefreshObjects()
{
	static volatile LONG enabled = 1;
	return enabled;
}

// Small bounded report beside metro.exe. The general 3Dmigoto log also enables
// per-frame dumps that write gigabytes and stall the game.
inline void Log(const char *format, ...)
{
	static SRWLOCK lock = SRWLOCK_INIT;
	static FILE *file = nullptr;
	static int lines = 0;
	AcquireSRWLockExclusive(&lock);
	if (lines < 4000) {
		if (!lines++) {
			MoveFileExW(L"vr_nextgen_log.txt", L"vr_nextgen_previous.txt", MOVEFILE_REPLACE_EXISTING);
			_wfopen_s(&file, L"vr_nextgen_log.txt", L"w");
		}
		if (file) {
			fprintf(file, "[%llu] ", GetTickCount64());
			va_list args;
			va_start(args, format);
			vfprintf(file, format, args);
			va_end(args);
			fflush(file);
		}
	}
	ReleaseSRWLockExclusive(&lock);
}
}

// cb_main_matrices1. Next-Gen appends the previous view, inverse view and
// projection (rows 22..31) after the Legacy fields, which keep their offsets.
inline UINT MetroCameraBytes()
{
	static const UINT bytes = NextGen::Active() ? 512 : 352;
	return bytes;
}

// Base for all Legacy addresses. Committed zero pages, never executable.
inline HMODULE MetroLegacyImage()
{
	static const HMODULE image = NextGen::Active()
		? static_cast<HMODULE>(VirtualAlloc(nullptr, NextGen::kLegacyImageSize,
			MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE))
		: GetModuleHandleW(nullptr);
	return image;
}
