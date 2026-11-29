// Nexus 3 shared helpers (server and client): FNV-1a hash, a small LZSS compressor for client scripts, and the
// NXV value format used by script messages (server <-> client Lua). Header-only, no allocations beyond std::string.
// Every decoder here is written for hostile input: it never reads or writes out of bounds and fails instead.
#pragma once
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace nxcodec {
inline uint32_t fnv1a(const void *data, size_t n, uint32_t h = 2166136261u) {
	const unsigned char *p = (const unsigned char *)data;
	for (size_t i = 0; i < n; i++) { h ^= p[i]; h *= 16777619u; }
	return h;
}

// ---------------------------------------------------------------- LZSS: groups of 8 items behind one flag byte (bit set = match)
// match = 2 bytes: offset-1 (12 bits, window 4096), length-3 (4 bits, 3..18)
inline std::string lz_pack(const std::string &in) {
	std::string out; const size_t n = in.size(); if (!n) return out;
	const unsigned char *s = (const unsigned char *)in.data();
	std::vector<int> head(1 << 13, -1), prev(n, -1);
	auto hash3 = [&](size_t i) { return ((s[i] << 5) ^ (s[i + 1] << 2) ^ s[i + 2] ^ (s[i] >> 3) * 31) & ((1 << 13) - 1); };
	size_t i = 0;
	while (i < n) {
		size_t flag_pos = out.size(); out += '\0'; unsigned char flags = 0;
		for (int item = 0; item < 8 && i < n; item++) {
			size_t best_len = 0, best_off = 0;
			if (i + 3 <= n) {
				int h = hash3(i), cand = head[h], tries = 48;
				while (cand >= 0 && tries-- > 0 && i - (size_t)cand <= 4096) {
					size_t l = 0, maxl = n - i < 18 ? n - i : 18;
					while (l < maxl && s[cand + l] == s[i + l]) l++;
					if (l > best_len) { best_len = l; best_off = i - (size_t)cand; if (l == 18) break; }
					cand = prev[cand];
				}
			}
			size_t step = 1;
			if (best_len >= 3) {
				flags |= (unsigned char)(1 << item); int o = (int)best_off - 1;
				out += (char)(o & 0xFF); out += (char)(((o >> 8) << 4) | (int)(best_len - 3)); step = best_len;
			} else out += (char)s[i];
			for (size_t k = 0; k < step; k++, i++) if (i + 3 <= n) { int h = hash3(i); prev[i] = head[h]; head[h] = (int)i; }
		}
		out[flag_pos] = (char)flags;
	}
	return out;
}
// false = corrupt input or the result is not exactly raw_size bytes
inline bool lz_unpack(const unsigned char *p, size_t n, size_t raw_size, std::string &out) {
	out.clear(); out.reserve(raw_size); size_t i = 0;
	while (out.size() < raw_size) {
		if (i >= n) return false;
		unsigned flags = p[i++];
		for (int item = 0; item < 8 && out.size() < raw_size; item++) {
			if (flags & (1u << item)) {
				if (i + 2 > n) return false;
				size_t off = (size_t)p[i] | ((size_t)(p[i + 1] >> 4) << 8); off += 1; size_t len = (size_t)(p[i + 1] & 15) + 3; i += 2;
				if (off > out.size() || out.size() + len > raw_size) return false;
				size_t from = out.size() - off;
				for (size_t k = 0; k < len; k++) out += out[from + k];       // byte by byte: overlapping copies repeat a pattern
			} else { if (i >= n) return false; out += (char)p[i++]; }
		}
	}
	return i == n;
}

// ---------------------------------------------------------------- NXV: a tiny binary format for Lua values (nil, booleans, numbers, strings, tables)
enum { NXV_NIL = 0, NXV_FALSE = 1, NXV_TRUE = 2, NXV_I32 = 3, NXV_F64 = 4, NXV_STR = 5, NXV_TABLE = 6, NXV_I64 = 7 };
enum { NXV_MAX_DEPTH = 16, NXV_MAX_ITEMS = 20000 };
struct W {
	std::string b;
	void u8(int v) { b += (char)(v & 0xFF); }
	void u16(unsigned v) { b += (char)(v & 0xFF); b += (char)((v >> 8) & 0xFF); }
	void u32(uint32_t v) { for (int i = 0; i < 4; i++) b += (char)((v >> (8 * i)) & 0xFF); }
	void i64(int64_t v) { uint64_t u = (uint64_t)v; for (int i = 0; i < 8; i++) b += (char)((u >> (8 * i)) & 0xFF); }
	void f64(double d) { uint64_t u; memcpy(&u, &d, 8); for (int i = 0; i < 8; i++) b += (char)((u >> (8 * i)) & 0xFF); }
	void num(double d) { if (d == (double)(int32_t)d && !(d == 0 && std::signbit(d))) { u8(NXV_I32); u32((uint32_t)(int32_t)d); } else { u8(NXV_F64); f64(d); } }
	void integer(int64_t v) { if (v >= INT32_MIN && v <= INT32_MAX) { u8(NXV_I32); u32((uint32_t)(int32_t)v); } else { u8(NXV_I64); i64(v); } }
	void str(const char *s, size_t n) { if (n > 65535) n = 65535; u8(NXV_STR); u16((unsigned)n); b.append(s, n); }
};
struct R {
	const unsigned char *p, *e; bool ok = true; int items = 0;
	int u8() { if (p >= e) { ok = false; return 0; } return *p++; }
	unsigned u16() { unsigned a = (unsigned)u8(); return a | ((unsigned)u8() << 8); }
	uint32_t u32() { uint32_t v = 0; for (int i = 0; i < 4; i++) v |= (uint32_t)u8() << (8 * i); return v; }
	int64_t i64() { uint64_t v = 0; for (int i = 0; i < 8; i++) v |= (uint64_t)u8() << (8 * i); return (int64_t)v; }
	double f64() { uint64_t v = 0; for (int i = 0; i < 8; i++) v |= (uint64_t)u8() << (8 * i); double d; memcpy(&d, &v, 8); return d; }
	bool bytes(size_t n, const char **out) { if ((size_t)(e - p) < n) { ok = false; return false; } *out = (const char *)p; p += n; return true; }
};
}
