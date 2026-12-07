// Codex 1.2 test: vtables + symbols on real binaries.
//   vtmass cs.so mp.dll   -> Linux vtables (symbols) and Windows vtables (RTTI, PE mapped by hand), then compares them:
//                            same class names, same slot counts, and the Linux names of known Ham slots.
#include "codex.h"
#include <dlfcn.h>
#include <cstdio>
#include <fstream>
#include <map>
#include <set>
#include <sys/mman.h>
#pragma pack(push, 1)
struct DosH { uint16_t e_magic; uint8_t pad[58]; int32_t e_lfanew; };
struct FileH { uint16_t Machine, NumberOfSections; uint32_t TimeDateStamp, PtrSym, NumSym; uint16_t SizeOpt, Chars; };
struct DataDir { uint32_t VirtualAddress, Size; };
struct OptH { uint16_t Magic; uint8_t a, b; uint32_t SizeOfCode, SizeInit, SizeUninit, Entry, BaseOfCode, BaseOfData, ImageBase, SectAlign, FileAlign;
              uint16_t v[6]; uint32_t Win32, SizeOfImage, SizeOfHeaders, CheckSum; uint16_t Subsys, DllChars; uint32_t s[4], LoaderFlags, NumRva; DataDir dd[16]; };
struct SecH { char Name[8]; uint32_t VirtualSize, VirtualAddress, SizeOfRawData, PtrRaw, PtrReloc, PtrLine; uint16_t NReloc, NLine; uint32_t Chars; };
#pragma pack(pop)
static int pass = 0, fails = 0;
#define CHECK(c, ...) do { if (c) ++pass; else { ++fails; printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

static Module map_pe(const char *path)
{
	std::ifstream f(path, std::ios::binary); std::vector<uint8_t> file((std::istreambuf_iterator<char>(f)), {});
	auto *dos = (DosH *)file.data(); auto *fh = (FileH *)(file.data() + dos->e_lfanew + 4); auto *oh = (OptH *)(fh + 1); auto *sh = (SecH *)((uint8_t *)oh + fh->SizeOpt);
	uint8_t *img = (uint8_t *)mmap(nullptr, oh->SizeOfImage, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	memcpy(img, file.data(), oh->SizeOfHeaders);
	Module m; m.name = "mp.dll"; m.base = (uintptr_t)img; m.size = oh->SizeOfImage; m.elf = false; m.syms_loaded = true;
	m.segs.push_back({(uintptr_t)img, (uintptr_t)img + oh->SizeOfHeaders, true, false, false});
	for (int i = 0; i < fh->NumberOfSections; ++i) {
		memcpy(img + sh[i].VirtualAddress, file.data() + sh[i].PtrRaw, std::min(sh[i].SizeOfRawData, sh[i].VirtualSize ? sh[i].VirtualSize : sh[i].SizeOfRawData));
		bool x = sh[i].Chars & 0x20000000;
		m.segs.push_back({(uintptr_t)img + sh[i].VirtualAddress, (uintptr_t)img + sh[i].VirtualAddress + (sh[i].VirtualSize ? sh[i].VirtualSize : sh[i].SizeOfRawData), true, !x, x});
	}
	uint32_t delta = (uint32_t)(uintptr_t)img - oh->ImageBase; DataDir rd = oh->dd[5];
	for (uint8_t *p = img + rd.VirtualAddress, *e = p + rd.Size; p + 8 <= e;) {
		uint32_t va = *(uint32_t *)p, sz = *(uint32_t *)(p + 4); if (sz < 8) break;
		for (uint16_t *r = (uint16_t *)(p + 8); (uint8_t *)r < p + sz; ++r) if ((*r >> 12) == 3) *(uint32_t *)(img + va + (*r & 0xFFF)) += delta;
		p += sz;
	}
	return m;
}

int main(int argc, char **argv)
{
	guard_install();
	if (argc < 3) { printf("usage: vtmass cs.so mp.dll\n"); return 1; }
	void *h = dlopen(argv[1], RTLD_LAZY | RTLD_LOCAL);
	if (!h) { printf("dlopen: %s\n", dlerror()); return 1; }
	mod_refresh();
	std::string bn = argv[1]; bn = bn.substr(bn.find_last_of('/') + 1);
	Module *lm = mod_find(bn.c_str());
	CHECK(lm, "linux module");
	auto lv = vtables_find(*lm);
	auto ls = symbols_list(*lm);
	printf("linux: %zu vtables, %zu symbols\n", lv.size(), ls.size());
	CHECK(lv.size() > 500, "linux vtable count %zu", lv.size());

	Module wm = map_pe(argv[2]);
	auto wv = vtables_find(wm);
	auto ws = symbols_list(wm);
	printf("windows: %zu vtables (RTTI), %zu exports\n", wv.size(), ws.size());
	CHECK(wv.size() > 300, "windows vtable count %zu", wv.size());
	int ents = 0; for (auto &s : ws) if (s.name == "weapon_ak47" || s.name == "player") ++ents;
	CHECK(ents == 2, "exports weapon_ak47 + player");

	std::map<std::string, const VTable *> L, W;
	for (auto &v : lv) if (!L.count(v.cls)) L[v.cls] = &v;
	for (auto &v : wv) if (!W.count(v.cls)) W[v.cls] = &v;
	int both = 0, same = 0, wonly = 0;
	std::vector<std::string> diff;
	for (auto &w : W) {
		auto it = L.find(w.first);
		if (it == L.end()) { ++wonly; continue; }
		++both;
		if (it->second->slots.size() == w.second->slots.size()) ++same;
		else if (diff.size() < 12) diff.push_back(w.first + " L" + std::to_string(it->second->slots.size()) + " W" + std::to_string(w.second->slots.size()));
	}
	printf("classes on both: %d, same slot count: %d (%.1f%%), windows-only names: %d\n", both, same, both ? 100.0 * same / both : 0, wonly);
	for (auto &d : diff) printf("   differs: %s\n", d.c_str());
	if (getenv("VTDBG")) { const VTable *a = L["CBot"], *b = W["CBot"]; uintptr_t o; for (size_t i = 0; a && b && i < b->slots.size(); ++i) printf("   CBot[%zu] L %s | W +%X\n", i, i < a->slots.size() ? sym_name_at(*lm, a->slots[i], &o).c_str() : "-", (unsigned)(b->slots[i] - wm.base)); }
	CHECK(both > 300, "classes on both %d", both);

	auto name_of = [&](const VTable *v, int i) { uintptr_t off = 0; return i < (int)v->slots.size() ? sym_name_at(*lm, v->slots[i], &off) : std::string("?"); };
	const VTable *pl = L.count("CBasePlayer") ? L["CBasePlayer"] : nullptr, *pw = W.count("CBasePlayer") ? W["CBasePlayer"] : nullptr;
	CHECK(pl && pw, "CBasePlayer on both");
	if (pl && pw) {
		printf("CBasePlayer: linux %zu slots, windows %zu slots\n", pl->slots.size(), pw->slots.size());
		CHECK(name_of(pl, 12).find("TakeDamage") != std::string::npos, "linux slot 12 = TakeDamage (%s)", name_of(pl, 12).c_str());
		CHECK(name_of(pl, 76).find("Jump") != std::string::npos, "linux slot 76 = Jump (%s)", name_of(pl, 76).c_str());
		CHECK(pl->slots.size() == pw->slots.size(), "CBasePlayer slot counts");
		CHECK(class_of_vtable_in(wm, pw->addr) == "CBasePlayer", "windows class_of_vtable (RTTI): %s", class_of_vtable_in(wm, pw->addr).c_str());
		CHECK(class_of_vtable_in(*lm, pl->addr) == "CBasePlayer", "linux class_of_vtable: %s", class_of_vtable_in(*lm, pl->addr).c_str());
		// same function on both: compare a Windows slot with the function that uses a string of the Linux one
		SigMade sm; std::string e;
		bool u = sig_make(pw->slots[12], wm, sm, e, 160);
		printf("windows CBasePlayer::TakeDamage = mp.dll+%X, sig %s\n", (unsigned)(pw->slots[12] - wm.base), u ? sm.text.c_str() : e.c_str());
		CHECK(u, "unique windows sig for slot 12");
	}
	// a Windows slot must be the same function the Linux name describes: check through shared string references
	int checked = 0, agree = 0;
	for (auto &w : W) {
		auto it = L.find(w.first);
		if (it == L.end() || it->second->slots.size() != w.second->slots.size()) continue;
		for (size_t i = 0; i < w.second->slots.size() && checked < 4000; ++i) {
			FuncBody bl, bw; std::string e1, e2;
			if (!analyze_func(*lm, it->second->slots[i], bl, e1, 4000) || !analyze_func(wm, w.second->slots[i], bw, e2, 4000)) continue;
			std::string sl, sw;
			auto good = [](const std::string &t) { if (t.size() < 5) return false; for (unsigned char ch : t) if (ch < 32 || ch > 126) return false; return true; };
			for (uintptr_t a : bl.strings) { std::string t; if (mem_cstr(a, t, 200) && good(t)) { sl = t; break; } }
			if (sl.empty() || bw.strings.empty()) continue;
			bool hit = false;
			for (uintptr_t a : bw.strings) { mem_cstr(a, sw, 200); if (sw == sl) { hit = true; break; } }
			++checked; if (hit) ++agree;
			else if (getenv("VTDBG") && checked < 400) { uintptr_t o; printf("  miss %s[%zu] %s  L:'%.40s' W0:'%.40s'\n", w.first.c_str(), i, sym_name_at(*lm, it->second->slots[i], &o).c_str(), sl.c_str(), (mem_cstr(bw.strings[0], sw, 200), sw.c_str())); }
		}
	}
	printf("slot identity check via strings: %d/%d slots agree (%.1f%%)\n", agree, checked, checked ? 100.0 * agree / checked : 0);
	CHECK(checked > 50 && agree * 100 >= checked * 90, "slot identity >= 90%%");
	if (getenv("XREFS")) {      // Linux xref strings: how many find exactly one function in mp.dll
		std::ifstream xf(getenv("XREFS")); std::string line; int n = 0, one = 0, none = 0, many = 0;
		while (std::getline(xf, line)) { if (line.empty()) continue; ++n;
			auto r = xref_string(wm, line, 4); std::set<uintptr_t> fs; for (auto &x : r) fs.insert(x.func);
			if (fs.size() == 1) ++one; else if (fs.empty()) ++none; else ++many; }
		printf("xref strings on mp.dll: %d, exactly one function %d, none %d, several %d\n", n, one, none, many);
		CHECK(one * 100 >= n * 80, "xref portability >= 80%%");
	}
	printf("VTMASS: %d passed, %d failed\n", pass, fails);
	return fails ? 1 : 0;
}
