// Windows gamedata generator: mp.dll (mapped by hand) + the Linux cs.so of the same build ->
// a codex_gamedata_windows.txt in the format of codex_research.lua (Windows mode), with a signature for every function.
//   wingd cs.so mp.dll xrefs.tsv out.txt        (xrefs.tsv: "<linux name>\t<xref string>" lines from the Linux catalog)
#include "codex.h"
#include <dlfcn.h>
#include <cstdio>
#include <ctime>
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

static Module map_pe(const char *path, size_t &filesize)
{
	std::ifstream f(path, std::ios::binary); std::vector<uint8_t> file((std::istreambuf_iterator<char>(f)), {});
	filesize = file.size();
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
	if (argc < 5) { printf("usage: wingd cs.so mp.dll xrefs.tsv out.txt\n"); return 1; }
	if (!dlopen(argv[1], RTLD_LAZY | RTLD_LOCAL)) { printf("dlopen: %s\n", dlerror()); return 1; }
	mod_refresh();
	std::string bn = argv[1]; bn = bn.substr(bn.find_last_of('/') + 1);
	Module *lm = mod_find(bn.c_str());
	size_t wsize = 0;
	Module wm = map_pe(argv[2], wsize);
	auto lv = vtables_find(*lm), wv = vtables_find(wm);
	std::map<std::string, const VTable *> L;
	for (auto &v : lv) if (!L.count(v.cls)) L[v.cls] = &v;
	std::map<uintptr_t, std::string> sigs;
	int sig_ok = 0, sig_bad = 0;
	auto sig_of = [&](uintptr_t a) -> std::string {
		auto it = sigs.find(a);
		if (it != sigs.end()) return it->second;
		SigMade sm; std::string e;
		std::string r = sig_make(a, wm, sm, e, 160) ? sm.text : "";
		if (r.empty()) ++sig_bad; else ++sig_ok;
		return sigs[a] = r;
	};
	char hb[32];
	auto off = [&](uintptr_t a) { snprintf(hb, sizeof hb, "+%06X", (unsigned)(a - wm.base)); return std::string(hb); };
	std::vector<std::string> out;
	int classes = 0, slots = 0, named = 0;
	out.push_back("");
	out.push_back("=================================== VIRTUAL FUNCTIONS (vtable hooks, vindex) =====================================================");
	std::map<std::string, const VTable *> W;
	for (auto &v : wv) if (!W.count(v.cls)) W[v.cls] = &v;
	for (auto &w : W) {
		const VTable *v = w.second, *l = L.count(v->cls) ? L[v->cls] : nullptr;
		// Linux names of the slots. GCC has two destructor entries (complete + deleting) where MSVC has one (scalar
		// deleting destructor): drop the second of each such pair when that makes the counts equal.
		std::vector<std::string> ln;
		if (l) for (uintptr_t p : l->slots) { uintptr_t o = 0; std::string n = sym_name_at(*lm, p, &o); ln.push_back(n.empty() || o ? "?" : n); }
		if (l && ln.size() > v->slots.size()) {
			std::vector<std::string> t2;
			size_t extra = ln.size() - v->slots.size();
			for (size_t i = 0; i < ln.size(); ++i) {
				if (extra && i > 0 && ln[i].find("::~") != std::string::npos && ln[i - 1].find("::~") != std::string::npos) { --extra; continue; }
				t2.push_back(ln[i]);
			}
			if (t2.size() == v->slots.size()) ln = t2;
		}
		bool same = l && ln.size() == v->slots.size();
		char t[512];
		snprintf(t, sizeof t, "class %s  (%zu virtual functions, vtable %s)%s", v->cls.c_str(), v->slots.size(), off(v->addr).c_str(),
		         l && !same ? ("   (Linux has " + std::to_string(l->slots.size()) + " slots: names not mapped)").c_str() : (l && l->slots.size() != v->slots.size() ? "   (one destructor slot less than Linux: GCC has two)" : ""));
		out.push_back(""); out.push_back(t); ++classes;
		for (size_t i = 0; i < v->slots.size(); ++i) {
			std::string nm = "?";
			if (same) { nm = ln[i]; if (nm != "?") ++named; }
			std::string own = nm.substr(0, nm.find("::") == std::string::npos ? 0 : nm.find("::"));
			std::string s = sig_of(v->slots[i]);
			snprintf(t, sizeof t, "  [%3zu] %s%s   %s%s", i, nm.c_str(), (!own.empty() && own != v->cls && nm != "?") ? "   (inherited)" : "",
			         off(v->slots[i]).c_str(), s.empty() ? "" : ("   sig \"" + s + "\"").c_str());
			out.push_back(t); ++slots;
		}
	}
	// non-virtual functions through the Linux xref strings
	out.push_back("");
	out.push_back("=================================== FUNCTIONS FOUND ON WINDOWS (by the xref strings of the Linux catalog) ===============================");
	std::ifstream xf(argv[3]); std::string line; int xn = 0, xfound = 0;
	std::vector<std::pair<std::string, std::string>> rows;
	while (std::getline(xf, line)) {
		size_t tab = line.find('\t'); if (tab == std::string::npos) continue;
		std::string name = line.substr(0, tab), text = line.substr(tab + 1);
		std::string unesc; for (size_t i = 0; i < text.size(); ++i) { if (text[i] == '\\' && i + 1 < text.size()) { char c = text[++i]; unesc += c == 'n' ? '\n' : c; } else unesc += text[i]; }
		++xn;
		auto r = xref_string(wm, unesc, 4);
		std::set<uintptr_t> fs; for (auto &x : r) fs.insert(x.func);
		if (fs.size() != 1 || !*fs.begin()) continue;
		++xfound;
		uintptr_t f = *fs.begin();
		std::string s = sig_of(f);
		rows.push_back({name, "  " + off(f) + "  " + name + "   xref \"" + text + "\"" + (s.empty() ? "" : "   sig \"" + s + "\"")});
	}
	std::sort(rows.begin(), rows.end());
	for (auto &r : rows) out.push_back(r.second);
	char t[256]; snprintf(t, sizeof t, "  (%d of %d Linux xref strings found exactly one function in mp.dll)", xfound, xn); out.push_back(t);
	// exports = entity classnames
	out.push_back("");
	out.push_back("=================================== ENTITY CLASSNAMES (mp.dll exports) ==================================================================");
	std::string row; int ents = 0, inrow = 0;
	for (auto &e : symbols_list(wm)) {
		bool lower = !e.name.empty(); for (char c : e.name) if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')) lower = false;
		if (!lower) continue;
		char b[64]; snprintf(b, sizeof b, "%-28s", e.name.c_str()); row += b; ++ents;
		if (++inrow == 4) { out.push_back("  " + row); row.clear(); inrow = 0; }
	}
	if (!row.empty()) out.push_back("  " + row);

	std::ofstream o(argv[4]);
	char hdr[1024];
	time_t now = time(nullptr); char date[32]; strftime(date, sizeof date, "%Y-%m-%d", gmtime(&now));
	o << "Codex gamedata - mp.dll (Windows) - ReGameDLL 5.30.0.814 - generated " << date << " from mp.dll + the Linux cs.so of the same build\n";
	snprintf(hdr, sizeof hdr, "game:   cstrike/dlls/mp.dll  size %zu KB  (offsets \"+XXXXXX\" are relative to the start of mp.dll; signatures are for this build)\n", wsize / 1024); o << hdr;
	o << "names:  vtable slots get the Linux name when the class has the same slot count on both platforms; other functions are found by their xref string\n";
	snprintf(hdr, sizeof hdr, "SUMMARY: %d classes with vtables (RTTI), %d virtual slots (%d named from Linux), %d functions found by xref, %d entity classnames, %d signatures (%d functions without a unique one)\n",
	         classes, slots, named, xfound, ents, sig_ok, sig_bad); o << hdr;
	o << "\nHow to use it (Codex 1.2):\n";
	o << "  [N] virtual : codex.func{ name = \"X\", conv = \"thiscall\", this = \"entity\", vindex = N, args = {...}, ret = ... }   (vindex: no signature needed)\n";
	o << "  function    : codex.func{ name = \"X\", conv = \"thiscall\", symbol = \"Class::Method\", sig = { windows = \"<sig below>\" }, xref = \"<xref>\", args = {...} }\n";
	o << "  Member variables (pdata, both platforms): see the MEMBER VARIABLES section of codex_gamedata.txt, or cx.field(id, \"m_iTeam\").\n";
	for (auto &l : out) o << l << "\n";
	printf("%s", hdr + 0);
	printf("classes %d slots %d named %d xref %d/%d ents %d sigs %d bad %d\n", classes, slots, named, xfound, xn, ents, sig_ok, sig_bad);
	return 0;
}
