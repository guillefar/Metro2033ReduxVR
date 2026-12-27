#pragma once
// Single-pass stereo patch on shader assembly. Next-Gen shaders carry no RDEF,
// which the HLSL decompiler needs, so PatchHLSL fails on nearly all of them.
// Same contract as kEyeCode in StereoSinglePass.cpp: the low bit of
// SV_InstanceID selects the eye and render target slice, and the second eye's
// clip position is reprojected with IniParams rows 8..11.
#include <cctype>
#include <cstdio>
#include <string>
#include <vector>

namespace StereoAsmPatch {
enum class Result { Patched, NoPosition, AlreadyArrayed, Unsupported };

struct Row { std::string name, system; int reg = -1; };

inline bool ParseRow(const std::string &line, Row &row)
{
	char name[64] = {}, mask[8] = {}, reg[16] = {}, system[16] = {};
	int index = 0;
	if (sscanf(line.c_str(), "// %63s %d%7c %15s %15s", name, &index, mask, reg, system) != 5) return false;
	row.name = name; row.system = system;
	row.reg = isdigit((unsigned char)reg[0]) ? atoi(reg) : -1;
	return true;
}

// Replaces whole register tokens, e.g. "o1." but not "o11." or "vo1.".
inline void Rename(std::string &line, const std::string &from, const std::string &to)
{
	for (size_t at = line.find(from + "."); at != std::string::npos; at = line.find(from + ".", at)) {
		if (at && (isalnum((unsigned char)line[at - 1]) || line[at - 1] == '_')) { ++at; continue; }
		line.replace(at, from.size(), to);
		at += to.size();
	}
}

inline Result Patch(const std::string &in, std::string *out)
{
	std::vector<std::string> lines;
	for (size_t at = 0; at < in.size();) {
		size_t end = in.find('\n', at);
		if (end == std::string::npos) end = in.size();
		lines.push_back(in.substr(at, end - at));
		if (!lines.back().empty() && lines.back().back() == '\r') lines.back().pop_back();
		at = end + 1;
	}
	int section = 0, position = -1, instance = -1, maxIn = -1, maxOut = -1, temps = 0;
	bool instanceDeclared = false; // the signature lists it even when the code never reads it
	size_t lastIn = 0, lastOut = 0, noInput = 0, model = 0, firstCode = 0;
	for (size_t i = 0; i < lines.size(); ++i) {
		const std::string &line = lines[i];
		if (line.compare(0, 2, "//") == 0) {
			if (line == "// Input signature:") section = 1;
			else if (line == "// Output signature:") section = 2;
			else if (line == "// no Input") noInput = i;
			Row row;
			if (!section || !ParseRow(line, row)) continue;
			if (section == 1) {
				lastIn = i;
				if (row.reg > maxIn) maxIn = row.reg;
				if (row.system == "INSTID") instance = row.reg;
			} else {
				lastOut = i;
				if (row.reg > maxOut) maxOut = row.reg;
				if (row.system == "POS") position = row.reg;
				if (row.system == "RTINDEX") return Result::AlreadyArrayed;
			}
			continue;
		}
		if (line.compare(0, 3, "vs_") == 0) { model = i; continue; }
		if (!model || line.empty()) continue;
		if (line.compare(0, 9, "dcl_temps") == 0) temps = atoi(line.c_str() + 9);
		if (line.compare(0, 13, "dcl_input_sgv") == 0 && line.find("instance_id") != std::string::npos)
			instanceDeclared = true;
		if (line.compare(0, 4, "dcl_") != 0 && !firstCode) firstCode = i;
		// Subroutines and conditional returns would need their own epilogue.
		if (line.find("retc") != std::string::npos || line.find("label") != std::string::npos
			|| line.find("t120") != std::string::npos) return Result::Unsupported;
	}
	if (position < 0) return Result::NoPosition;
	if (!model || !firstCode || !lastOut || (!lastIn && !noInput) || maxOut >= 31 || maxIn >= 31
		|| lines[model] != "vs_5_0") return Result::Unsupported;

	const auto reg = [](char kind, int n) { return kind + std::to_string(n); };
	const std::string pos = reg('r', temps), eye = reg('r', temps + 1), row = reg('r', temps + 2),
		moved = reg('r', temps + 3), id = reg('r', temps + 4);
	const std::string slice = reg('o', maxOut + 1), oPos = reg('o', position);
	const std::string vId = reg('v', instance >= 0 ? instance : maxIn + 1);

	std::string s;
	bool declared = false, returned = false;
	const auto emit = [&s](const std::string &line) { s += line; s += '\n'; };
	const auto signature = [&emit](const char *name, int r, const char *system) {
		char text[128];
		sprintf_s(text, "// %-20s %5d   x    %8d %8s %7s   x   ", name, 0, r, system, "uint");
		emit(text);
	};
	for (size_t i = 0; i < lines.size(); ++i) {
		std::string line = lines[i];
		if (noInput && i == noInput && !lastIn) {
			emit("// Name                 Index   Mask Register SysValue  Format   Used");
			emit("// -------------------- ----- ------ -------- -------- ------- ------");
			signature("SV_InstanceID", maxIn + 1, "INSTID");
			continue;
		}
		if (i <= model) {
			emit(line);
			if (lastIn && i == lastIn && instance < 0) signature("SV_InstanceID", maxIn + 1, "INSTID");
			if (i == lastOut) signature("SV_RenderTargetArrayIndex", maxOut + 1, "RTINDEX");
			continue;
		}
		if (line.compare(0, 9, "dcl_temps") == 0) continue;
		if (i == firstCode) {
			emit("dcl_resource_texture1d (float,float,float,float) t120");
			if (!instanceDeclared) emit("dcl_input_sgv " + vId + ".x, instance_id");
			emit("dcl_output_siv " + slice + ".x, rendertarget_array_index");
			emit("dcl_temps " + std::to_string(temps + 5));
			emit("and " + eye + ".x, " + vId + ".x, l(1)");
			if (instance >= 0) emit("ushr " + id + ".x, " + vId + ".x, l(1)");
			declared = true;
		}
		if (declared) {
			Rename(line, oPos, pos);
			if (instance >= 0) Rename(line, vId, id);
			const size_t text = line.find_first_not_of(" \t");
			if (text != std::string::npos && line.compare(text, std::string::npos, "ret") == 0) {
				emit("mov " + slice + ".x, " + eye + ".x");
				emit("if_nz " + eye + ".x");
				for (int k = 0; k < 4; ++k) {
					emit("ld_indexable(texture1d)(float,float,float,float) " + row + ".xyzw, l("
						+ std::to_string(8 + k) + ", 0, 0, 0), t120.xyzw");
					emit("dp4 " + moved + "." + "xyzw"[k] + ", " + row + ".xyzw, " + pos + ".xyzw");
				}
				emit("mov " + pos + ".xyzw, " + moved + ".xyzw");
				emit("endif");
				emit("mov " + oPos + ".xyzw, " + pos + ".xyzw");
				returned = true;
			}
		}
		emit(line);
	}
	if (!returned) return Result::Unsupported;
	*out = s;
	return Result::Patched;
}
}
