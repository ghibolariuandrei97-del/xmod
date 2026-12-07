// Codex 1.2: symbol listing and vtable discovery.
//   Linux:   vtables come from the ELF symbol table (_ZTV<class>), names demangled.
//   Windows: vtables come from MSVC RTTI: TypeDescriptor (".?AVClass@@") <- CompleteObjectLocator <- vtable[-1].
//   Both:    a vtable is the run of pointers to code of the same module that starts at its address.
#include "codex.h"
#include <algorithm>
#include <unordered_map>
#include <unordered_set>

static bool code_of(const Module &m, uintptr_t a)
{
	const Segment *s = m.seg_of(a);
	return s && s->x;
}
static bool rd32(const Module &m, uintptr_t a, uint32_t &v)
{
	const Segment *s = m.seg_of(a);
	if (!s || a + 4 > s->hi) return false;
	return mem_read_orig(a, &v, 4);                     // Codex's own vtable hooks undone: the game's function
}
static void read_slots(const Module &m, uintptr_t vt, size_t limit, std::vector<uintptr_t> &out)
{
	for (size_t i = 0; i < limit; ++i) {
		uint32_t p;
		if (!rd32(m, vt + 4 * i, p) || !code_of(m, p)) break;
		out.push_back(p);
	}
}

// ".?AVCBasePlayer@@" -> "CBasePlayer", ".?AVBar@foo@@" -> "foo::Bar"; templates (?$) stay as they are
std::string msvc_type_name(const std::string &raw)
{
	if (raw.size() < 6 || raw.compare(0, 3, ".?A") != 0) return raw;
	std::string body = raw.substr(4);
	if (body.size() < 2 || body.compare(body.size() - 2, 2, "@@") != 0 || body.find('?') != std::string::npos) return raw;
	body.resize(body.size() - 2);
	std::vector<std::string> parts;
	size_t s = 0;
	while (s <= body.size()) {
		size_t e = body.find('@', s);
		if (e == std::string::npos) e = body.size();
		if (e > s) parts.push_back(body.substr(s, e - s));
		s = e + 1;
	}
	if (parts.empty()) return raw;
	std::string r;
	for (size_t i = parts.size(); i-- > 0;) { r += parts[i]; if (i) r += "::"; }
	return r;
}

std::vector<VTable> vtables_find(Module &m)
{
	std::vector<VTable> out;
	mod_load_symbols(m);
	if (m.elf) {
		for (auto &s : m.syms) {
			if (s.func || s.name.compare(0, 4, "_ZTV") != 0 || s.size < 12) continue;
			VTable v;
			v.raw = s.name;
			std::string d = demangle(s.name);
			v.cls = d.compare(0, 11, "vtable for ") == 0 ? d.substr(11) : d;
			v.addr = s.addr + 8;                                  // [offset to top][typeinfo] then the slots
			read_slots(m, v.addr, std::min<size_t>(s.size / 4 - 2, 2048), v.slots);
			if (!v.slots.empty()) out.push_back(std::move(v));
		}
	} else {
		// 1. type descriptors: {pVFTable, spare, ".?AV...\0"}
		std::unordered_map<uint32_t, std::string> td;
		for (auto &sg : m.segs) {
			if (sg.x || !sg.r) continue;
			for (uintptr_t p = sg.lo + 8; p + 6 < sg.hi; ++p) {
				const char *c = (const char *)p;
				if (c[0] != '.' || c[1] != '?' || c[2] != 'A' || (c[3] != 'V' && c[3] != 'U')) continue;
				std::string name;
				if (!mem_cstr(p, name, 512) || name.size() < 6) continue;
				td[(uint32_t)(p - 8)] = name;
				p += name.size();
			}
		}
		if (td.empty()) return out;
		// 2. complete object locators {sig 0, offset, cdOffset, pTypeDescriptor, pClassHierarchy}, primary (offset 0) only
		std::unordered_map<uint32_t, uint32_t> col;            // COL -> TD
		for (auto &sg : m.segs) {
			if (sg.x || !sg.r) continue;
			for (uintptr_t p = (sg.lo + 3) & ~(uintptr_t)3; p + 20 <= sg.hi; p += 4) {
				const uint32_t *w = (const uint32_t *)p;
				if (w[0] != 0 || w[1] != 0) continue;
				if (td.count(w[3]) && m.contains(w[4])) col[(uint32_t)p] = w[3];
			}
		}
		// 3. vtables: the dword before slot 0 points to the COL
		std::unordered_set<uint32_t> seen;
		for (auto &sg : m.segs) {
			if (sg.x || !sg.r) continue;
			for (uintptr_t p = (sg.lo + 3) & ~(uintptr_t)3; p + 8 <= sg.hi; p += 4) {
				uint32_t w = *(const uint32_t *)p;
				auto it = col.find(w);
				if (it == col.end() || !seen.insert((uint32_t)(p + 4)).second) continue;
				VTable v;
				v.raw = td[it->second];
				v.cls = msvc_type_name(v.raw);
				v.addr = p + 4;
				read_slots(m, v.addr, 2048, v.slots);
				if (!v.slots.empty()) out.push_back(std::move(v));
			}
		}
	}
	std::sort(out.begin(), out.end(), [](const VTable &a, const VTable &b) { return a.cls != b.cls ? a.cls < b.cls : a.addr < b.addr; });
	return out;
}

// Linux: every function/object symbol; Windows: the export directory (game DLLs export their entity classnames)
std::vector<Module::Sym> symbols_list(Module &m)
{
	mod_load_symbols(m);
	if (m.elf) return m.syms;
	std::vector<Module::Sym> out;
	uint32_t lfanew = 0, rva = 0, n = 0, names = 0, ords = 0, funcs = 0, nfunc = 0;
	if (!mem_read(m.base + 0x3C, &lfanew, 4) || lfanew > 0x1000) return out;
	if (!mem_read(m.base + lfanew + 0x78, &rva, 4) || !rva) return out;           // DataDirectory[0] of the PE32 optional header
	uintptr_t ed = m.base + rva;
	if (!mem_read(ed + 0x14, &nfunc, 4) || !mem_read(ed + 0x18, &n, 4) || !mem_read(ed + 0x1C, &funcs, 4) ||
	    !mem_read(ed + 0x20, &names, 4) || !mem_read(ed + 0x24, &ords, 4)) return out;
	for (uint32_t i = 0; i < n && i < 65536; ++i) {
		uint32_t nr = 0, fr = 0; uint16_t o = 0;
		if (!mem_read(m.base + names + 4 * i, &nr, 4) || !mem_read(m.base + ords + 2 * i, &o, 2) || o >= nfunc) continue;
		if (!mem_read(m.base + funcs + 4 * o, &fr, 4)) continue;
		std::string nm;
		if (!mem_cstr(m.base + nr, nm, 256)) continue;
		uintptr_t a = m.base + fr;
		out.push_back({nm, a, 0, code_of(m, a)});
	}
	std::sort(out.begin(), out.end(), [](const Module::Sym &a, const Module::Sym &b) { return a.addr < b.addr; });
	return out;
}

// C++ class name of an object from its vtable (Linux: the _ZTV symbol; Windows: RTTI) - "" if unknown
std::string class_of_vtable(uintptr_t vt)
{
	Module *m = mod_of(vt);
	return m ? class_of_vtable_in(*m, vt) : std::string();
}
std::string class_of_vtable_in(Module &mod, uintptr_t vt)
{
	Module *m = &mod;
	static std::unordered_map<uintptr_t, std::string> cache;   // vtables never move while the module is loaded
	auto it = cache.find(vt);
	if (it != cache.end()) return it->second;
	std::string r;
	if (m->elf) {
		mod_load_symbols(*m);
		auto ub = std::upper_bound(m->syms.begin(), m->syms.end(), vt, [](uintptr_t a, const Module::Sym &s) { return a < s.addr; });
		for (auto i = ub; i != m->syms.begin();) {
			--i;
			if (i->addr + 4096 < vt) break;
			if (!i->func && i->name.compare(0, 4, "_ZTV") == 0 && vt < i->addr + i->size) {
				std::string d = demangle(i->name);
				r = d.compare(0, 11, "vtable for ") == 0 ? d.substr(11) : d;
				break;
			}
		}
		if (!r.empty()) cache[vt] = r;
		return r;
	}
	uint32_t col = 0, td = 0, sig = 1;
	if (!mem_read(vt - 4, &col, 4) || !mem_read(col, &sig, 4) || sig != 0 || !mem_read(col + 12, &td, 4)) return "";
	std::string raw;
	if (!mem_cstr(td + 8, raw, 512) || raw.compare(0, 3, ".?A") != 0) return "";
	r = msvc_type_name(raw);
	cache[vt] = r;
	return r;
}
