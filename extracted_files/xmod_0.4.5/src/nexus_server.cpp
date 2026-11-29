// nexus_server.cpp - the server half of Nexus, built into xmod (no extra Metamod plugin, no extensions.ini line).
// xmod's own hooks call nexus_*() below; Lua sees it as  xmod.nexus.*  (registered through the normal extension API).
#include "xmod.h"
#include "../include/xmod_ext.h"
#include "../nexus/shared/nexus_proto.h"
#include "../nexus/shared/nexus_codec.h"
#include <map>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <string>
#include <vector>
extern "C" const XmodApi *xmod_get_api(uint32_t abi);
static const XmodApi *X = nullptr;
static XmodExt *g_ext = nullptr;
#ifndef FL_CLIENT
#define FL_CLIENT (1 << 3)
#endif
#ifndef FL_FAKECLIENT
#define FL_FAKECLIENT (1 << 13)
#endif

// ------------------------------------------------------------------------------------------------ per-player state
struct Upd {                          // one element update (only the masked fields are meaningful)
	unsigned mask = 0; int type = 0;
	int xf = 0, yf = 0, xp = 0, yp = 0, wf = 0, hf = 0, wp = 0, hp = 0;
	unsigned char col[4] = {255, 255, 255, 255}, col2[4] = {0, 0, 0, 0};
	int anchor = 0, flags = 0, layer = 0, group = 0, scale = 256, value = 0, ent = 0, wx = 0, wy = 0, wz = 0, maxdist = 0, life = 0, fin = 0, fout = 0;
	std::string text, image;
};
struct Op { int kind; int id; Upd u; std::string raw; };            // kind = NX_OP_*; raw = pre-encoded payload for everything except SET
enum { ST_NONE = 0, ST_PROBE, ST_HELLO, ST_READY, ST_ABSENT };
struct Player {
	int state = ST_NONE, userid = 0, attempts = 0, token = 0, reqid = 0;
	float next = 0, budget = 0, cmd_window = 0; int cmds = 0;
	std::string version; int w = 0, h = 0, caps = 0, proto = 0;
	std::deque<Op> q; unsigned long long sent_bytes = 0, sent_msgs = 0, dropped = 0;
	// Nexus 3 client Lua
	std::map<int, int> lua;                     // script slot -> LS_* state on this client
	std::map<int, std::string> lua_err;
	std::deque<std::pair<int, size_t>> uploads; // (slot, next offset) still to stream
	std::string up; bool up_open = false; float up_window = 0; int up_count = 0;
};
enum { LS_OFFERED = 1, LS_SENDING, LS_OK, LS_ERROR };
static Player g_pl[33];
static int g_msgid = 0, g_reqbase = 1313000000;
static float g_last_time = 0;
static cvar_t cv_rate = {(char *)"nexus_rate", (char *)"5000", 0, 0, nullptr};                   // bytes per second per player
static cvar_t cv_debug = {(char *)"nexus_debug", (char *)"0", 0, 0, nullptr};

static void nlogf(const char *fmt, ...) { char b[512]; va_list ap; va_start(ap, fmt); vsnprintf(b, sizeof b, fmt, ap); va_end(ap); if (X) X->log(b); }
static edict_t *ent_of(int id) { return (id >= 1 && id <= gpGlobals->maxClients) ? INDEXENT(id) : nullptr; }
static bool is_human(edict_t *e) { return e && !e->free && e->pvPrivateData && (e->v.flags & FL_CLIENT) && !(e->v.flags & FL_FAKECLIENT) && g_engfuncs.pfnGetPlayerUserId(e) > 0; }

// ------------------------------------------------------------------------------------------------ encoding
static void w8(std::string &b, int v) { b += (char)(v & 0xFF); }
static void w16(std::string &b, int v) { b += (char)(v & 0xFF); b += (char)((v >> 8) & 0xFF); }
static void wstr(std::string &b, const std::string &s) { size_t n = s.size() > 255 ? 255 : s.size(); w8(b, (int)n); b.append(s, 0, n); }
static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static std::string encode_set(int id, const Upd &u, bool with_text) {
	std::string b; unsigned mask = u.mask; if (!with_text) mask &= ~NX_F_TEXT;
	w8(b, NX_OP_SET); w16(b, id); w8(b, u.type); w16(b, (int)mask);
	if (mask & NX_F_POS) { w16(b, u.xf); w16(b, u.yf); w16(b, u.xp); w16(b, u.yp); }
	if (mask & NX_F_SIZE) { w16(b, u.wf); w16(b, u.hf); w16(b, u.wp); w16(b, u.hp); }
	if (mask & NX_F_COLOR) b.append((const char *)u.col, 4);
	if (mask & NX_F_COLOR2) b.append((const char *)u.col2, 4);
	if (mask & NX_F_STYLE) { w8(b, u.anchor); w8(b, u.flags); w8(b, u.layer); w8(b, u.group); }
	if (mask & NX_F_SCALE) w16(b, u.scale);
	if (mask & NX_F_TEXT) wstr(b, u.text);
	if (mask & NX_F_IMAGE) wstr(b, u.image);
	if (mask & NX_F_VALUE) w16(b, u.value);
	if (mask & NX_F_WORLD) { w16(b, u.ent); w16(b, u.wx); w16(b, u.wy); w16(b, u.wz); w16(b, u.maxdist); }
	if (mask & NX_F_LIFE) { w16(b, u.life); w8(b, u.fin); w8(b, u.fout); }
	return b;
}
static size_t utf8_cut(const std::string &s, size_t pos, size_t max) {      // largest n <= max that does not split a UTF-8 sequence
	size_t n = s.size() - pos < max ? s.size() - pos : max;
	while (n > 0 && pos + n < s.size() && ((unsigned char)s[pos + n] & 0xC0) == 0x80) n--;
	return n ? n : (s.size() - pos < max ? s.size() - pos : max);
}
// turns one queued op into one or more wire blobs (each <= NEXUS_MAX_MSG)
static void encode_op(const Op &op, std::vector<std::string> &out) {
	if (op.kind != NX_OP_SET) { out.push_back(op.raw); return; }
	std::string full = encode_set(op.id, op.u, true);
	if (!(op.u.mask & NX_F_TEXT) || (op.u.text.size() <= 100 && full.size() <= NEXUS_MAX_MSG - 4)) { out.push_back(full); return; }
	out.push_back(encode_set(op.id, op.u, false));                     // long text travels separately, in pieces
	size_t pos = 0; bool first = true;
	do {
		size_t n = utf8_cut(op.u.text, pos, 170);
		std::string b; w8(b, NX_OP_TEXT); w16(b, op.id); w8(b, first ? 0 : 1); wstr(b, op.u.text.substr(pos, n)); out.push_back(b);
		pos += n; first = false;
	} while (pos < op.u.text.size());
}
static void send_blob(edict_t *e, const std::string &b) {
	g_engfuncs.pfnMessageBegin(MSG_ONE, g_msgid, nullptr, e);
	for (unsigned char c : b) g_engfuncs.pfnWriteByte(c);
	g_engfuncs.pfnMessageEnd();
}

// ------------------------------------------------------------------------------------------------ queue
static void merge(Upd &dst, const Upd &s) {
	dst.type = s.type;
	if (s.mask & NX_F_POS) { dst.xf = s.xf; dst.yf = s.yf; dst.xp = s.xp; dst.yp = s.yp; }
	if (s.mask & NX_F_SIZE) { dst.wf = s.wf; dst.hf = s.hf; dst.wp = s.wp; dst.hp = s.hp; }
	if (s.mask & NX_F_COLOR) memcpy(dst.col, s.col, 4);
	if (s.mask & NX_F_COLOR2) memcpy(dst.col2, s.col2, 4);
	if (s.mask & NX_F_STYLE) { dst.anchor = s.anchor; dst.flags = s.flags; dst.layer = s.layer; dst.group = s.group; }
	if (s.mask & NX_F_SCALE) dst.scale = s.scale;
	if (s.mask & NX_F_TEXT) dst.text = s.text;
	if (s.mask & NX_F_IMAGE) dst.image = s.image;
	if (s.mask & NX_F_VALUE) dst.value = s.value;
	if (s.mask & NX_F_WORLD) { dst.ent = s.ent; dst.wx = s.wx; dst.wy = s.wy; dst.wz = s.wz; dst.maxdist = s.maxdist; }
	if (s.mask & NX_F_LIFE) { dst.life = s.life; dst.fin = s.fin; dst.fout = s.fout; }
	dst.mask |= s.mask;
}
static bool q_room(Player &p) { if (p.q.size() >= 4096) { p.dropped++; return false; } return true; }
static void q_set(Player &p, int id, const Upd &u) {
	for (auto it = p.q.rbegin(); it != p.q.rend(); ++it) {             // coalesce with a pending update of the same element (latest value wins)
		if (it->kind == NX_OP_CLEAR || it->kind == NX_OP_RESET) break;     // never move an update in front of a clear
		if (it->id != id || it->kind != NX_OP_SET && it->kind != NX_OP_DEL && it->kind != NX_OP_ANIM && it->kind != NX_OP_TEXT) continue;
		if (it->kind == NX_OP_SET) { merge(it->u, u); return; }
		break;                                                           // a DEL / ANIM for this id is in between: keep the order
	}
	if (!q_room(p)) return;
	Op op; op.kind = NX_OP_SET; op.id = id; op.u = u; p.q.push_back(op);
}
static void q_raw(Player &p, int kind, int id, const std::string &raw) {
	if (kind == NX_OP_DEL) for (auto it = p.q.begin(); it != p.q.end();) { if (it->id == id && (it->kind == NX_OP_SET || it->kind == NX_OP_ANIM)) it = p.q.erase(it); else ++it; }
	if (kind == NX_OP_KEYS || kind == NX_OP_CURSOR || kind == NX_OP_CAMERA || kind == NX_OP_MUSIC) for (auto it = p.q.begin(); it != p.q.end();) { if (it->kind == kind) it = p.q.erase(it); else ++it; }
	if (kind == NX_OP_INPUT) for (auto it = p.q.begin(); it != p.q.end();) { if (it->kind == kind) it = p.q.erase(it); else ++it; }
	if (kind == NX_OP_SHAPE || kind == NX_OP_LIGHT || kind == NX_OP_VIEW || kind == NX_OP_ENTFX)       // a newer state of the same thing replaces the pending one
		for (auto it = p.q.begin(); it != p.q.end();) { if (it->kind == kind && (it->id == id || (kind == NX_OP_ENTFX && id == 0))) it = p.q.erase(it); else ++it; }
	if (kind == NX_OP_RESET) p.q.clear();
	if (!q_room(p)) return;
	Op op; op.kind = kind; op.id = id; op.raw = raw; p.q.push_back(op);
}
// ------------------------------------------------------------------------------------------------ Nexus 3: client Lua scripts (registry + streaming)
struct Script { std::string name, raw, packed; uint32_t hash = 0; int slot = 0; bool lz = false, stale = false; };
static std::vector<Script> g_scripts; static int g_next_slot = 1;
static Script *script_by_slot(int slot) { for (auto &s : g_scripts) if (s.slot == slot) return &s; return nullptr; }
static Script *script_by_name(const std::string &n) { for (auto &s : g_scripts) if (s.name == n) return &s; return nullptr; }
static std::string lua_offer(const Script &s) {
	std::string b; w8(b, NX_OP_LUA); w8(b, NX_LUA_OFFER); w16(b, s.slot);
	for (int i = 0; i < 4; i++) w8(b, (int)(s.hash >> (8 * i)));
	uint32_t rs = (uint32_t)s.raw.size(), ps = (uint32_t)s.packed.size(); for (int i = 0; i < 4; i++) w8(b, (int)(rs >> (8 * i))); for (int i = 0; i < 4; i++) w8(b, (int)(ps >> (8 * i)));
	w8(b, s.lz ? 1 : 0); wstr(b, s.name); return b;
}
static void lua_offer_to(Player &p, const Script &s) { if (!(p.caps & NX_CAP_LUA)) return; p.lua[s.slot] = LS_OFFERED; p.lua_err.erase(s.slot); q_raw(p, NX_OP_LUA, 0, lua_offer(s)); }
static void lua_unload_on(Player &p, int slot) {
	if (!(p.caps & NX_CAP_LUA)) return;
	for (auto it = p.uploads.begin(); it != p.uploads.end();) { if (it->first == slot || slot == 0) it = p.uploads.erase(it); else ++it; }
	if (slot) { p.lua.erase(slot); p.lua_err.erase(slot); } else { p.lua.clear(); p.lua_err.clear(); }
	std::string b; w8(b, NX_OP_LUA); w8(b, NX_LUA_UNLOAD); w16(b, slot); q_raw(p, NX_OP_LUA, 0, b);
}
// keeps a few chunks of the scripts being downloaded in the queue (streamed lazily, so a big script never fills the 4096-op queue)
static void lua_fill(Player &p) {
	while (!p.uploads.empty() && p.q.size() < 24) {
		auto &u = p.uploads.front(); Script *s = script_by_slot(u.first);
		if (!s || u.second >= s->packed.size()) { p.uploads.pop_front(); continue; }
		size_t n = s->packed.size() - u.second; if (n > 170) n = 170;
		std::string b; w8(b, NX_OP_LUA); w8(b, NX_LUA_CHUNK); w16(b, s->slot); uint32_t off = (uint32_t)u.second; for (int i = 0; i < 4; i++) w8(b, (int)(off >> (8 * i)));
		wstr(b, s->packed.substr(u.second, n)); u.second += n;
		Op op; op.kind = NX_OP_LUA; op.id = 0; op.raw = b; p.q.push_back(op);
	}
}
static void flush_player(int id, Player &p, float dt) {
	lua_fill(p);
	float rate = cv_rate.value < 500 ? 500 : cv_rate.value;
	float burst = rate * 0.25f; if (burst > 1200) burst = 1200; if (burst < 400) burst = 400;   // small bursts: the engine's reliable buffer holds < 4 KB and
	p.budget += rate * dt; if (p.budget > burst) p.budget = burst;                               // overflowing it drops the player ("Reliable channel overflowed")
	edict_t *e = ent_of(id); if (!e) return;
	std::string msg; int sent = 0;
	while (!p.q.empty() && sent < 4) {
		std::vector<std::string> blobs; encode_op(p.q.front(), blobs);
		size_t need = 0; for (auto &b : blobs) need += b.size();
		if (p.budget < (float)need && !(sent == 0 && msg.empty() && p.budget >= burst * 0.95f)) break;   // an op larger than the burst still goes out when the bucket is full
		p.q.pop_front(); p.budget -= (float)need;
		for (auto &b : blobs) {
			if (msg.size() + b.size() > NEXUS_MAX_MSG) { send_blob(e, msg); p.sent_bytes += msg.size(); p.sent_msgs++; msg.clear(); sent++; }
			msg += b;
		}
	}
	if (!msg.empty()) { send_blob(e, msg); p.sent_bytes += msg.size(); p.sent_msgs++; }
}

// ------------------------------------------------------------------------------------------------ handshake / lifecycle
static void reset_player(int id, bool notify) {
	Player &p = g_pl[id];
	if (notify && p.state == ST_READY) { XmodValue *a = X->val_array(); X->val_push(a, X->val_int(id)); X->emit_event("nexus_lost", a); }
	p = Player();
}
static XmodValue *info_value(const Player &p) {
	XmodValue *m = X->val_map();
	X->val_set(m, "version", X->val_cstr(p.version.c_str())); X->val_set(m, "proto", X->val_int(p.proto)); X->val_set(m, "w", X->val_int(p.w)); X->val_set(m, "h", X->val_int(p.h));
	X->val_set(m, "gl", X->val_bool(p.caps & NX_CAP_GL)); X->val_set(m, "cursor", X->val_bool(p.caps & NX_CAP_CURSOR)); X->val_set(m, "world", X->val_bool(p.caps & NX_CAP_WORLD));
	X->val_set(m, "images", X->val_bool(p.caps & NX_CAP_IMAGES)); X->val_set(m, "caps", X->val_int(p.caps)); X->val_set(m, "urls", X->val_bool(p.caps & NX_CAP_URL)); X->val_set(m, "fx", X->val_bool(p.caps & NX_CAP_FX)); X->val_set(m, "lua", X->val_bool(p.caps & NX_CAP_LUA));
	return m;
}
static void send_hello(int id) {
	Player &p = g_pl[id]; edict_t *e = ent_of(id); if (!e || !g_msgid) return;
	if (!p.token) p.token = 1 + (rand() % 65000);
	std::string b; w8(b, NX_OP_HELLO); w16(b, p.token); send_blob(e, b);
	p.state = ST_HELLO; p.attempts++; p.next = gpGlobals->time + 4.0f;
}
static void probe(int id) {
	Player &p = g_pl[id]; edict_t *e = ent_of(id); if (!e) return;
	if (p.attempts >= 4) { p.state = ST_ABSENT; return; }
	p.attempts++; p.next = gpGlobals->time + 3.0f; p.state = ST_PROBE;
	if (g_engfuncs.pfnQueryClientCvarValue2) { p.reqid = ++g_reqbase; g_engfuncs.pfnQueryClientCvarValue2(e, NEXUS_CVAR, p.reqid); }
	else p.state = ST_ABSENT;                                           // engine without client cvar queries: Nexus cannot be detected safely, stay off
}
static void think() {
	float now = gpGlobals->time, dt = now - g_last_time; if (dt < 0 || dt > 1) dt = 0; g_last_time = now;
	cv_rate.value = g_engfuncs.pfnCVarGetFloat ? g_engfuncs.pfnCVarGetFloat("nexus_rate") : 5000;
	for (int id = 1; id <= gpGlobals->maxClients && id <= 32; id++) {
		Player &p = g_pl[id]; edict_t *e = ent_of(id);
		if (!is_human(e)) { if (p.state != ST_NONE) reset_player(id, true); continue; }
		int uid = g_engfuncs.pfnGetPlayerUserId(e);
		if (p.userid != uid) { reset_player(id, true); p.userid = uid; p.next = now + 1.5f; }     // a new player took this slot
		if (p.state == ST_NONE && now >= p.next) probe(id);
		else if (p.state == ST_PROBE && now >= p.next) probe(id);
		else if (p.state == ST_HELLO && now >= p.next) { if (p.attempts >= 4) p.state = ST_ABSENT; else send_hello(id); }
		else if (p.state == ST_READY) flush_player(id, p, dt);
	}
}

// ------------------------------------------------------------------------------------------------ Metamod hooks
void nexus_start_frame() { if (X && g_msgid) think(); }
void nexus_server_activate() {
	if (!X) return;
	if (!g_msgid && g_engfuncs.pfnRegUserMsg) g_msgid = g_engfuncs.pfnRegUserMsg(NEXUS_MSG_NAME, -1);
	for (int i = 1; i <= 32; i++) reset_player(i, true);               // every client reconnects on a map change and starts clean
	g_last_time = 0;
}
void nexus_client_disconnect(edict_t *e) { int id = ENTINDEX(e); if (X && id >= 1 && id <= 32) reset_player(id, true); }
void nexus_cvar_value2(const edict_t *e, int req, const char *name, const char *value) {
	if (!X) return;
	int id = ENTINDEX(const_cast<edict_t *>(e));
	if (id >= 1 && id <= 32 && g_pl[id].state == ST_PROBE && g_pl[id].reqid == req && name && !strcmp(name, NEXUS_CVAR)) {
		Player &p = g_pl[id];
		if (value && value[0] >= '0' && value[0] <= '9') { p.attempts = 0; send_hello(id); }
		else p.state = ST_ABSENT;                                         // "Bad CVAR request": this client has no Nexus
	}
}
static bool safe_name(const std::string &s);
static bool cmd_allowed(Player &p) {                                  // max 80 Nexus commands per second per player
	float now = gpGlobals->time; if (now - p.cmd_window >= 1.0f || now < p.cmd_window) { p.cmd_window = now; p.cmds = 0; }
	return ++p.cmds <= 80;
}
static void lua_command(int id, Player &p, int argc); static void lua_upmsg(int id, Player &p);
bool nexus_client_command(edict_t *e) {             // true = it was a Nexus command (do not pass it on)
	const char *c = CMD_ARGV(0);
	if (!c || strncmp(c, "nexus_", 6)) return false;
	int id = ENTINDEX(e); if (id < 1 || id > 32 || !X) return true;
	Player &p = g_pl[id]; if (!cmd_allowed(p)) return true;
	int argc = CMD_ARGC();
	if (!strcmp(c, "nexus_hello") && argc >= 7) {
		if (p.state != ST_HELLO || atoi(CMD_ARGV(6)) != p.token) return true;
		p.proto = atoi(CMD_ARGV(1)); std::string v = CMD_ARGV(2); if (v.size() > 16) v.resize(16);
		for (char &ch : v) if (!(isalnum((unsigned char)ch) || ch == '.' || ch == '-')) ch = '?';
		p.version = v; p.w = clampi(atoi(CMD_ARGV(3)), 0, 16384); p.h = clampi(atoi(CMD_ARGV(4)), 0, 16384); p.caps = atoi(CMD_ARGV(5));
		if (p.proto != NEXUS_PROTO) { nlogf("nexus: player %d has protocol %d (server has %d) - ignored, the client library must be updated", id, p.proto, NEXUS_PROTO); p.state = ST_ABSENT; return true; }
		p.state = ST_READY; p.q.clear(); p.budget = 600;
		std::string r; w8(r, NX_OP_RESET); q_raw(p, NX_OP_RESET, 0, r);
		if (p.caps & NX_CAP_LUA) for (auto &sc : g_scripts) if (!sc.stale) lua_offer_to(p, sc);
		XmodValue *a = X->val_array(); X->val_push(a, X->val_int(id)); X->val_push(a, info_value(p)); X->emit_event("nexus_ready", a);
		if (cv_debug.value) nlogf("nexus: player %d ready (client %s, %dx%d, caps %d)", id, p.version.c_str(), p.w, p.h, p.caps);
	} else if (!strcmp(c, "nexus_key") && argc >= 3 && p.state == ST_READY) {
		XmodValue *a = X->val_array(); X->val_push(a, X->val_int(id)); X->val_push(a, X->val_int(clampi(atoi(CMD_ARGV(1)), 0, 255))); X->val_push(a, X->val_bool(atoi(CMD_ARGV(2)) != 0));
		X->emit_event("nexus_key", a);
	} else if (!strcmp(c, "nexus_data") && argc >= 3 && p.state == ST_READY) {
		std::string ch = CMD_ARGV(1), hex = CMD_ARGV(2), data;
		if (safe_name(ch) && ch.size() <= 31 && hex.size() <= NEXUS_MAX_DATA * 2 && hex.size() % 2 == 0) {
			bool ok = true; auto hv = [&](char x) { if (x >= '0' && x <= '9') return x - '0'; if (x >= 'a' && x <= 'f') return x - 'a' + 10; if (x >= 'A' && x <= 'F') return x - 'A' + 10; ok = false; return 0; };
			for (size_t i = 0; i < hex.size(); i += 2) { int a = hv(hex[i]), b = hv(hex[i + 1]); data += (char)(a * 16 + b); }
			if (ok) { XmodValue *a = X->val_array(); X->val_push(a, X->val_int(id)); X->val_push(a, X->val_cstr(ch.c_str())); X->val_push(a, X->val_str(data.data(), data.size())); X->emit_event("nexus_data", a); }
		}
	} else if (!strcmp(c, "nexus_url") && argc >= 3 && p.state == ST_READY) {
		XmodValue *a = X->val_array(); X->val_push(a, X->val_int(id)); X->val_push(a, X->val_int(clampi(atoi(CMD_ARGV(1)), 0, 65535))); X->val_push(a, X->val_int(clampi(atoi(CMD_ARGV(2)), 0, 9)));
		X->emit_event("nexus_url", a);
	} else if (!strcmp(c, "nexus_lua") && argc >= 3 && p.state == ST_READY && (p.caps & NX_CAP_LUA)) {
		lua_command(id, p, argc);
	} else if (!strcmp(c, "nexus_lm") && argc >= 3 && p.state == ST_READY && (p.caps & NX_CAP_LUA)) {
		lua_upmsg(id, p);
	} else if (!strcmp(c, "nexus_click") && argc >= 3 && p.state == ST_READY) {
		XmodValue *a = X->val_array(); X->val_push(a, X->val_int(id)); X->val_push(a, X->val_int(clampi(atoi(CMD_ARGV(1)), 0, 65535))); X->val_push(a, X->val_int(clampi(atoi(CMD_ARGV(2)), 0, 3)));
		X->emit_event("nexus_click", a);
	}
	return true;
}

// ------------------------------------------------------------------------------------------------ Lua-facing functions (all sync: they only queue bytes)
static bool get_num(const XmodValue *m, const char *k, double &out) { const XmodValue *v = X->val_get(m, k); int t = X->val_type(v); if (t != XV_INT && t != XV_NUM) return false; out = X->val_get_num(v, 0); return true; }
static bool get_flag(const XmodValue *m, const char *k, bool &present) { const XmodValue *v = X->val_get(m, k); present = X->val_type(v) == XV_BOOL; return present && X->val_get_bool(v, 0); }
static bool get_color(const XmodValue *m, const char *k, unsigned char *c) {
	const XmodValue *v = X->val_get(m, k); if (X->val_type(v) != XV_ARRAY || X->val_len(v) < 3) return false;
	for (int i = 0; i < 4; i++) c[i] = (unsigned char)clampi((int)X->val_get_num(X->val_at(v, i), i == 3 ? 255 : 0), 0, 255);
	return true;
}
static bool get_vec(const XmodValue *m, const char *k, int *o) {
	const XmodValue *v = X->val_get(m, k); if (X->val_type(v) != XV_ARRAY || X->val_len(v) < 3) return false;
	for (int i = 0; i < 3; i++) o[i] = clampi((int)X->val_get_num(X->val_at(v, i), 0), -32767, 32767);
	return true;
}
static int frac(double f) { return clampi((int)(f * 10000.0 + (f < 0 ? -0.5 : 0.5)), -32767, 32767); }
static bool safe_name(const std::string &s) {
	if (s.empty() || s.size() > NEXUS_MAX_NAME || s[0] == '/' || s.find("..") != std::string::npos) return false;
	for (char c : s) if (!(isalnum((unsigned char)c) || c == '_' || c == '-' || c == '.' || c == '/')) return false;
	return true;
}
static const char *const ANCHORS[] = {"topleft", "top", "topright", "left", "center", "right", "bottomleft", "bottom", "bottomright"};
static bool parse_props(const XmodValue *m, Upd &u, std::string &err) {
	if (X->val_type(m) != XV_MAP) { err = "props must be a table"; return false; }
	const char *t = X->val_get_str(X->val_get(m, "type"), nullptr);
	if (!t) { err = "props.type is required (\"text\", \"rect\", \"image\" or \"bar\")"; return false; }
	u.type = !strcmp(t, "text") ? NX_T_TEXT : !strcmp(t, "rect") ? NX_T_RECT : !strcmp(t, "image") ? NX_T_IMAGE : !strcmp(t, "bar") ? NX_T_BAR : 0;
	if (!u.type) { err = "unknown element type"; return false; }
	double a, b; bool ha, hb;
	ha = get_num(m, "x", a); hb = get_num(m, "y", b); double c, d; bool hc = get_num(m, "px", c), hd = get_num(m, "py", d);
	if (ha || hb || hc || hd) { u.mask |= NX_F_POS; u.xf = ha ? frac(a) : 0; u.yf = hb ? frac(b) : 0; u.xp = hc ? clampi((int)c, -32767, 32767) : 0; u.yp = hd ? clampi((int)d, -32767, 32767) : 0; }
	ha = get_num(m, "w", a); hb = get_num(m, "h", b); hc = get_num(m, "pw", c); hd = get_num(m, "ph", d);
	if (ha || hb || hc || hd) { u.mask |= NX_F_SIZE; u.wf = ha ? frac(a) : 0; u.hf = hb ? frac(b) : 0; u.wp = hc ? clampi((int)c, -32767, 32767) : 0; u.hp = hd ? clampi((int)d, -32767, 32767) : 0; }
	if (get_color(m, "color", u.col)) u.mask |= NX_F_COLOR;
	if (get_color(m, "color2", u.col2)) u.mask |= NX_F_COLOR2;
	bool style = false, pr; u.flags = 0;
	const XmodValue *av = X->val_get(m, "anchor");
	if (X->val_type(av) == XV_STR) { style = true; const char *s = X->val_get_str(av, nullptr); u.anchor = -1; for (int i = 0; i < 9; i++) if (!strcmp(s, ANCHORS[i])) u.anchor = i; if (u.anchor < 0) { err = "unknown anchor"; return false; } }
	else if (X->val_type(av) == XV_INT) { style = true; u.anchor = clampi((int)X->val_get_int(av, 0), 0, 8); }
	if (get_num(m, "layer", a)) { style = true; u.layer = clampi((int)a, -127, 127); }
	if (get_num(m, "group", a)) { style = true; u.group = clampi((int)a, 0, 254); }
	static const struct { const char *k; int f; } FL[] = {{"shadow", NX_FL_SHADOW}, {"outline", NX_FL_OUTLINE}, {"click", NX_FL_CLICK}, {"occlude", NX_FL_OCCLUDE}, {"additive", NX_FL_ADDITIVE}, {"hidden", NX_FL_HIDDEN}, {"distscale", NX_FL_DISTSCALE}, {"markup", NX_FL_MARKUP}};
	for (auto &f : FL) { if (get_flag(m, f.k, pr)) u.flags |= f.f; if (pr) style = true; }
	if (style) u.mask |= NX_F_STYLE;
	if (get_num(m, "scale", a)) { u.mask |= NX_F_SCALE; u.scale = clampi((int)(a * 256.0), 16, 65535); }
	size_t n; const char *s = X->val_get_str(X->val_get(m, "text"), &n);
	if (s) { u.mask |= NX_F_TEXT; u.text.assign(s, n > NEXUS_MAX_TEXT ? NEXUS_MAX_TEXT : n); }
	s = X->val_get_str(X->val_get(m, "image"), &n);
	if (s) { u.image.assign(s, n); if (!safe_name(u.image)) { err = "bad image name (relative path, [a-zA-Z0-9_./-], max 63 chars)"; return false; } u.mask |= NX_F_IMAGE; }
	if (get_num(m, "value", a)) { u.mask |= NX_F_VALUE; u.value = clampi((int)(a * 10000.0), 0, 10000); }
	int v3[3]; bool he = get_num(m, "ent", a);
	if (he || get_vec(m, "pos3", v3) || X->val_get(m, "offset")) {
		u.mask |= NX_F_WORLD; u.ent = he ? clampi((int)a, 0, 4095) : 0;
		if (get_vec(m, u.ent ? "offset" : "pos3", v3)) { u.wx = v3[0]; u.wy = v3[1]; u.wz = v3[2]; }
		if (get_num(m, "maxdist", a)) u.maxdist = clampi((int)a, 0, 65535);
	}
	ha = get_num(m, "life", a); hb = get_num(m, "fadein", b); hc = get_num(m, "fadeout", c);
	if (ha || hb || hc) { u.mask |= NX_F_LIFE; u.life = ha ? clampi((int)(a * 100.0), 0, 65535) : 0; u.fin = hb ? clampi((int)(b * 20.0), 0, 255) : 0; u.fout = hc ? clampi((int)(c * 20.0), 0, 255) : 0; }
	return true;
}
// calls fn for the target player (id) or every ready player (id == 0); returns how many were addressed
template <class F> static int each(int id, F fn) {
	int n = 0;
	if (id == 0) { for (int i = 1; i <= 32; i++) if (g_pl[i].state == ST_READY) { fn(g_pl[i]); n++; } }
	else if (id >= 1 && id <= 32 && g_pl[id].state == ST_READY) { fn(g_pl[id]); n = 1; }
	return n;
}
static int arg_int(XmodCall *c, int i, int d = 0) { return (int)X->val_get_num(X->call_arg(c, i), d); }
static void ret_int(XmodCall *c, int v) { X->call_return(c, X->val_int(v)); }

static void f_has(XmodCall *c, void *) { int id = arg_int(c, 0); X->call_return(c, X->val_bool(id >= 1 && id <= 32 && g_pl[id].state == ST_READY)); }
static void f_info(XmodCall *c, void *) { int id = arg_int(c, 0); if (id >= 1 && id <= 32 && g_pl[id].state == ST_READY) X->call_return(c, info_value(g_pl[id])); }
static void f_players(XmodCall *c, void *) { XmodValue *a = X->val_array(); for (int i = 1; i <= 32; i++) if (g_pl[i].state == ST_READY) X->val_push(a, X->val_int(i)); X->call_return(c, a); }
static void f_set(XmodCall *c, void *) {          // set(player|0, elem_id, props) -> number of players addressed
	int id = arg_int(c, 0), eid = arg_int(c, 1); Upd u; std::string err;
	if (eid < 1 || eid > 65535) { X->call_error(c, "element id must be 1..65535"); return; }
	if (!parse_props(X->call_arg(c, 2), u, err)) { X->call_error(c, err.c_str()); return; }
	ret_int(c, each(id, [&](Player &p) { q_set(p, eid, u); }));
}
static void f_del(XmodCall *c, void *) { int id = arg_int(c, 0), eid = arg_int(c, 1); std::string b; w8(b, NX_OP_DEL); w16(b, eid); ret_int(c, each(id, [&](Player &p) { q_raw(p, NX_OP_DEL, eid, b); })); }
static void f_clear(XmodCall *c, void *) {        // clear(player|0 [, group])
	int id = arg_int(c, 0), grp = X->call_argc(c) >= 2 ? clampi(arg_int(c, 1), 0, 254) : 255; std::string b; w8(b, NX_OP_CLEAR); w8(b, grp);
	ret_int(c, each(id, [&](Player &p) {
		for (auto it = p.q.begin(); it != p.q.end();) { if (grp == 255 && (it->kind == NX_OP_SET || it->kind == NX_OP_ANIM || it->kind == NX_OP_DEL || it->kind == NX_OP_TEXT)) it = p.q.erase(it); else ++it; }
		q_raw(p, NX_OP_CLEAR, 0, b); }));
}
static void f_anim(XmodCall *c, void *) {         // anim(player|0, elem_id, {x=,y= | px=,py= | alpha= | scale= | value= | color=, time=, ease=, remove=})
	int id = arg_int(c, 0), eid = arg_int(c, 1); const XmodValue *m = X->call_arg(c, 2);
	if (X->val_type(m) != XV_MAP) { X->call_error(c, "usage: xmod.nexus.anim(player, elem_id, {alpha=0, time=1})"); return; }
	double t = 0.5, a, b2; get_num(m, "time", t); int dur = clampi((int)(t * 100.0), 1, 65535);
	const char *es = X->val_get_str(X->val_get(m, "ease"), nullptr); int ease = !es ? 1 : !strcmp(es, "linear") ? 0 : !strcmp(es, "inout") ? 2 : 1;
	bool pr; int fl = get_flag(m, "remove", pr) ? 1 : 0; int count = 0, total = 0; unsigned char col[4];
	auto push = [&](int prop, const std::string &target, bool last) {
		std::string b; w8(b, NX_OP_ANIM); w16(b, eid); w8(b, prop); b += target; w16(b, dur); w8(b, ease); w8(b, last ? fl : 0);
		total = each(id, [&](Player &p) { q_raw(p, NX_OP_ANIM, eid, b); }); count++;
	};
	std::vector<std::pair<int, std::string>> ops; std::string tg;
	bool hx = get_num(m, "x", a), hy = get_num(m, "y", b2);
	if (hx && hy) { tg.clear(); w16(tg, frac(a)); w16(tg, frac(b2)); ops.emplace_back(NX_A_POS, tg); }
	hx = get_num(m, "px", a); hy = get_num(m, "py", b2);
	if (hx && hy) { tg.clear(); w16(tg, clampi((int)a, -32767, 32767)); w16(tg, clampi((int)b2, -32767, 32767)); ops.emplace_back(NX_A_PX, tg); }
	if (get_num(m, "alpha", a)) { tg.clear(); w8(tg, clampi((int)a, 0, 255)); ops.emplace_back(NX_A_ALPHA, tg); }
	if (get_num(m, "scale", a)) { tg.clear(); w16(tg, clampi((int)(a * 256.0), 16, 65535)); ops.emplace_back(NX_A_SCALE, tg); }
	if (get_num(m, "value", a)) { tg.clear(); w16(tg, clampi((int)(a * 10000.0), 0, 10000)); ops.emplace_back(NX_A_VALUE, tg); }
	if (get_color(m, "color", col)) { tg.assign((const char *)col, 4); ops.emplace_back(NX_A_COLOR, tg); }
	if (ops.empty()) { X->call_error(c, "anim needs at least one target: x+y, px+py, alpha, scale, value or color"); return; }
	for (size_t i = 0; i < ops.size(); i++) push(ops[i].first, ops[i].second, i + 1 == ops.size());
	ret_int(c, total);
}
static void f_keys(XmodCall *c, void *) {         // keys(player|0, { {key=<keynum>, block=true}, ... })   replaces the list; {} unsubscribes
	int id = arg_int(c, 0); const XmodValue *l = X->call_arg(c, 1); std::string b; w8(b, NX_OP_KEYS);
	size_t n = X->val_type(l) == XV_ARRAY ? X->val_len(l) : 0; if (n > NEXUS_MAX_KEYS) n = NEXUS_MAX_KEYS; w8(b, (int)n);
	for (size_t i = 0; i < n; i++) { const XmodValue *k = X->val_at(l, i); bool pr; int key = X->val_type(k) == XV_MAP ? (int)X->val_get_num(X->val_get(k, "key"), 0) : (int)X->val_get_num(k, 0);
		w8(b, clampi(key, 0, 255)); w8(b, (X->val_type(k) == XV_MAP && get_flag(k, "block", pr)) ? 1 : 0); }
	ret_int(c, each(id, [&](Player &p) { q_raw(p, NX_OP_KEYS, 0, b); }));
}
static void f_cursor(XmodCall *c, void *) { int id = arg_int(c, 0); std::string b; w8(b, NX_OP_CURSOR); w8(b, X->val_get_bool(X->call_arg(c, 1), 0) ? 1 : 0); ret_int(c, each(id, [&](Player &p) { q_raw(p, NX_OP_CURSOR, 0, b); })); }
static void f_sound(XmodCall *c, void *) {        // sound(player|0, "path/file.wav" [, volume 0..1])
	int id = arg_int(c, 0); size_t n; const char *s = X->val_get_str(X->call_arg(c, 1), &n); std::string name = s ? std::string(s, n) : "";
	if (!safe_name(name) || name.size() < 5 || name.compare(name.size() - 4, 4, ".wav")) { X->call_error(c, "sound must be a relative .wav path below sound/ ([a-zA-Z0-9_./-])"); return; }
	std::string b; w8(b, NX_OP_SOUND); w8(b, clampi((int)(X->val_get_num(X->call_arg(c, 2), 1.0) * 255.0), 0, 255)); wstr(b, name);
	ret_int(c, each(id, [&](Player &p) { q_raw(p, NX_OP_SOUND, 0, b); }));
}
static void f_camera(XmodCall *c, void *) {       // camera(player|0, {mode="third"|"fixed"|"off", dist=, height=, side=, collide=, pos={x,y,z}, angles={pitch,yaw,roll}, time=})
	int id = arg_int(c, 0); const XmodValue *m = X->call_arg(c, 1); int mode = 0, v[6] = {0, 0, 0, 0, 0, 0}, fl = 1; double t = 0.4, a; bool pr;
	if (X->val_type(m) == XV_MAP) {
		const char *ms = X->val_get_str(X->val_get(m, "mode"), nullptr);
		mode = !ms ? 0 : !strcmp(ms, "third") ? 1 : !strcmp(ms, "fixed") ? 2 : !strcmp(ms, "off") ? 0 : -1;
		if (mode < 0) { X->call_error(c, "camera mode must be \"third\", \"fixed\" or \"off\""); return; }
		get_num(m, "time", t); if (!get_flag(m, "collide", pr) && pr) fl = 0;
		if (mode == 1) { v[0] = 120; if (get_num(m, "dist", a)) v[0] = clampi((int)a, 16, 2000); if (get_num(m, "height", a)) v[1] = clampi((int)a, -500, 2000); if (get_num(m, "side", a)) v[2] = clampi((int)a, -500, 500); }
		if (mode == 2) { int p3[3];
			if (!get_vec(m, "pos", p3)) { X->call_error(c, "fixed camera needs pos = {x, y, z}"); return; }
			v[0] = p3[0]; v[1] = p3[1]; v[2] = p3[2];
			const XmodValue *an = X->val_get(m, "angles"); if (X->val_type(an) == XV_ARRAY) for (int i = 0; i < 3; i++) v[3 + i] = clampi((int)(X->val_get_num(X->val_at(an, i), 0) * 10.0), -32767, 32767); }
	}
	std::string b; w8(b, NX_OP_CAMERA); w8(b, mode); w16(b, clampi((int)(t * 100.0), 0, 65535)); w8(b, fl); for (int i = 0; i < 6; i++) w16(b, v[i]);
	ret_int(c, each(id, [&](Player &p) { q_raw(p, NX_OP_CAMERA, 0, b); }));
}
static void f_music(XmodCall *c, void *) {        // music(player|0, "sound/music/file.mp3" [, loop])   music(player|0) stops
	int id = arg_int(c, 0); size_t n; const char *s = X->val_get_str(X->call_arg(c, 1), &n); std::string name = s ? std::string(s, n) : ""; int mode = 0;
	if (!name.empty()) {
		if (!safe_name(name) || name.size() < 5 || name.compare(name.size() - 4, 4, ".mp3")) { X->call_error(c, "music must be a relative .mp3 path ([a-zA-Z0-9_./-]), e.g. \"sound/music/theme.mp3\""); return; }
		mode = X->val_get_bool(X->call_arg(c, 2), 0) ? 2 : 1;
	}
	std::string b; w8(b, NX_OP_MUSIC); w8(b, mode); wstr(b, name);
	ret_int(c, each(id, [&](Player &p) { q_raw(p, NX_OP_MUSIC, 0, b); }));
}
static void f_send(XmodCall *c, void *) {         // send(player|0, channel, data)  -> client plugins listening on that channel
	int id = arg_int(c, 0); size_t n, dn; const char *s = X->val_get_str(X->call_arg(c, 1), &n), *d = X->val_get_str(X->call_arg(c, 2), &dn);
	std::string ch = s ? std::string(s, n) : "";
	if (!safe_name(ch) || ch.size() > 31 || !d) { X->call_error(c, "usage: xmod.nexus.send(player, channel, data)  (channel: [a-zA-Z0-9_./-], max 31 chars)"); return; }
	if (dn > NEXUS_MAX_DATA) { X->call_error(c, "data is too long (max 96 bytes per message)"); return; }
	std::string b; w8(b, NX_OP_DATA); wstr(b, ch); wstr(b, std::string(d, dn));
	ret_int(c, each(id, [&](Player &p) { q_raw(p, NX_OP_DATA, 0, b); }));
}
static int g_url_req = 0;
static void f_open_url(XmodCall *c, void *) {      // open_url(player, "https://...", label) -> request id (the answer comes as event nexus_url(id, request, result))
	int id = arg_int(c, 0); size_t n, ln; const char *s = X->val_get_str(X->call_arg(c, 1), &n), *l = X->val_get_str(X->call_arg(c, 2), &ln);
	std::string url = s ? std::string(s, n) : "", label = l ? std::string(l, ln > 80 ? 80 : ln) : "";
	bool ok = url.size() >= 12 && url.size() <= 200 && !url.compare(0, 8, "https://");
	for (unsigned char ch : url) if (ch <= 32 || ch >= 127 || ch == '"' || ch == '\'' || ch == '\\') ok = false;
	if (!ok) { X->call_error(c, "url must start with https:// (max 200 chars, no spaces or quotes: use %20)"); return; }
	if (id < 1 || id > 32 || g_pl[id].state != ST_READY) { ret_int(c, 0); return; }
	if (!(g_pl[id].caps & NX_CAP_URL)) { ret_int(c, -1); return; }   // older client (unknown op would break its message) or the player has nexus_urls 0
	int req = g_url_req = g_url_req % 65000 + 1;
	std::string b; w8(b, NX_OP_URL); w16(b, req); wstr(b, url); wstr(b, label); q_raw(g_pl[id], NX_OP_URL, 0, b);
	ret_int(c, req);
}
static void f_reset(XmodCall *c, void *) { int id = arg_int(c, 0); std::string b; w8(b, NX_OP_RESET); ret_int(c, each(id, [&](Player &p) { q_raw(p, NX_OP_RESET, 0, b); })); }
static void svr_nexus() {                          // server console: nexus
	static const char *const ST[] = {"waiting", "probing", "hello", "READY", "no nexus"}; char buf[256];
	snprintf(buf, sizeof buf, "nexus %s (protocol %d, message id %d, rate %d B/s)\n", NEXUS_VERSION, NEXUS_PROTO, g_msgid, (int)cv_rate.value); g_engfuncs.pfnServerPrint(buf);
	for (int i = 1; i <= gpGlobals->maxClients && i <= 32; i++) { Player &p = g_pl[i]; if (p.state == ST_NONE && !p.userid) continue;
		snprintf(buf, sizeof buf, "  #%-2d %-9s client %-8s %dx%d caps %d  queued %zu  sent %llu B\n", i, ST[p.state], p.version.c_str(), p.w, p.h, p.caps, p.q.size(), p.sent_bytes); g_engfuncs.pfnServerPrint(buf); 
		if (p.caps & NX_CAP_LUA) { int okc = 0, errc = 0, load = 0; for (auto &kv : p.lua) { if (kv.second == LS_OK) okc++; else if (kv.second == LS_ERROR) errc++; else load++; }
			snprintf(buf, sizeof buf, "       client lua: %d running, %d loading, %d failed\n", okc, load, errc); g_engfuncs.pfnServerPrint(buf); } }
	for (auto &s : g_scripts) { snprintf(buf, sizeof buf, "  client script %-24s slot %-4d %7zu bytes (%zu packed)%s\n", s.name.c_str(), s.slot, s.raw.size(), s.packed.size(), s.stale ? " [stale]" : ""); g_engfuncs.pfnServerPrint(buf); }
}
static void f_stats(XmodCall *c, void *) {
	XmodValue *m = X->val_map(); int ready = 0, absent = 0; unsigned long long bytes = 0, msgs = 0, dropped = 0; size_t queued = 0;
	for (int i = 1; i <= 32; i++) { Player &p = g_pl[i]; if (p.state == ST_READY) ready++; if (p.state == ST_ABSENT) absent++; bytes += p.sent_bytes; msgs += p.sent_msgs; dropped += p.dropped; queued += p.q.size(); }
	X->val_set(m, "ready", X->val_int(ready)); X->val_set(m, "without_nexus", X->val_int(absent)); X->val_set(m, "sent_bytes", X->val_int((int64_t)bytes)); X->val_set(m, "sent_messages", X->val_int((int64_t)msgs));
	X->val_set(m, "queued_ops", X->val_int((int64_t)queued)); X->val_set(m, "dropped_ops", X->val_int((int64_t)dropped)); X->val_set(m, "version", X->val_cstr(NEXUS_VERSION)); X->val_set(m, "proto", X->val_int(NEXUS_PROTO));
	X->call_return(c, m);
}


// ------------------------------------------------------------------------------------------------ Nexus 2: client effects and control
template <class F> static int each_fx(int id, F fn) {               // like each(), but only players whose client has the Nexus 2 effects
	int n = 0;
	for (int i = (id == 0 ? 1 : id); i <= (id == 0 ? 32 : id) && i >= 1 && i <= 32; i++) if (g_pl[i].state == ST_READY && (g_pl[i].caps & NX_CAP_FX)) { fn(g_pl[i]); n++; }
	return n;
}
static double num_or(const XmodValue *m, const char *k, double d) { double v; return (m && get_num(m, k, v)) ? v : d; }
static bool flag_of(const XmodValue *m, const char *k) { bool pr = false; return m && get_flag(m, k, pr); }
static void w16s(std::string &b, int v) { w16(b, v & 0xFFFF); }
static void fx_send(XmodCall *c, int id, int kind, int qid, const std::string &b) { ret_int(c, each_fx(id, [&](Player &p) { q_raw(p, kind, qid, b); })); }

static void f_fov(XmodCall *c, void *) {          // fov(player|0, fov 0=normal, time)
	int id = arg_int(c, 0); double fov = X->val_get_num(X->call_arg(c, 1), 0), t = X->val_get_num(X->call_arg(c, 2), 0);
	std::string b; w8(b, NX_OP_VIEW); w8(b, 1); w8(b, clampi((int)fov, 0, 170)); w16(b, clampi((int)(t * 100), 0, 65535)); fx_send(c, id, NX_OP_VIEW, 1, b);
}
static void f_shake(XmodCall *c, void *) {        // shake(player|0, amplitude_degrees, frequency, seconds)
	int id = arg_int(c, 0); double a = X->val_get_num(X->call_arg(c, 1), 2), f = X->val_get_num(X->call_arg(c, 2), 10), t = X->val_get_num(X->call_arg(c, 3), 1);
	std::string b; w8(b, NX_OP_VIEW); w8(b, 2); w16(b, clampi((int)(a * 100), 0, 65535)); w16(b, clampi((int)(f * 10), 0, 65535)); w16(b, clampi((int)(t * 100), 0, 65535)); fx_send(c, id, NX_OP_VIEW, 2, b);
}
static void f_sway(XmodCall *c, void *) {         // sway(player|0, amplitude_degrees (0 = off), speed)
	int id = arg_int(c, 0); double a = X->val_get_num(X->call_arg(c, 1), 0), sp = X->val_get_num(X->call_arg(c, 2), 1);
	std::string b; w8(b, NX_OP_VIEW); w8(b, 3); w16(b, clampi((int)(a * 100), 0, 65535)); w16(b, clampi((int)(sp * 100), 0, 65535)); fx_send(c, id, NX_OP_VIEW, 3, b);
}
static void f_punch(XmodCall *c, void *) {        // punch(player|0, pitch, yaw)  a view kick that settles by itself (visual only)
	int id = arg_int(c, 0); double pi = X->val_get_num(X->call_arg(c, 1), 0), ya = X->val_get_num(X->call_arg(c, 2), 0);
	std::string b; w8(b, NX_OP_VIEW); w8(b, 4); w16s(b, clampi((int)(pi * 100), -32767, 32767)); w16s(b, clampi((int)(ya * 100), -32767, 32767));
	ret_int(c, each_fx(id, [&](Player &p) { q_raw(p, NX_OP_EFFECT, 0, b); }));      // not coalesced: every kick counts
}
static const struct { const char *n; int bit; } INBITS[] = {{"attack", NX_IN_ATTACK}, {"attack2", NX_IN_ATTACK2}, {"jump", NX_IN_JUMP}, {"duck", NX_IN_DUCK}, {"move", NX_IN_MOVE},
	{"strafe", NX_IN_STRAFE}, {"use", NX_IN_USE}, {"reload", NX_IN_RELOAD}, {"walk", NX_IN_WALK}, {"look", NX_IN_LOOK}};
static int in_mask(const XmodValue *m, const char *k, std::string &err) {
	const XmodValue *v = X->val_get(m, k); if (X->val_type(v) != XV_ARRAY) return 0; int mask = 0;
	for (int i = 0; i < X->val_len(v); i++) { size_t n; const char *s = X->val_get_str(X->val_at(v, i), &n); bool hit = false;
		for (auto &e : INBITS) if (s && !strcmp(s, e.n)) { mask |= e.bit; hit = true; }
		if (!hit) err = std::string("unknown input '") + (s ? s : "?") + "' (attack attack2 jump duck move strafe use reload walk look)"; }
	return mask;
}
static void f_input(XmodCall *c, void *) {        // input(player|0, {block={...}, force={"duck","walk"}, sens=1, invert_x=, invert_y=})   input(player) = normal
	int id = arg_int(c, 0); const XmodValue *m = X->call_arg(c, 1); bool has = X->val_type(m) == XV_MAP; std::string err;
	int block = has ? in_mask(m, "block", err) : 0, force = has ? in_mask(m, "force", err) : 0; if (!err.empty()) { X->call_error(c, err.c_str()); return; }
	force &= NX_IN_DUCK | NX_IN_WALK | NX_IN_JUMP | NX_IN_ATTACK | NX_IN_ATTACK2 | NX_IN_USE;
	std::string b; w8(b, NX_OP_INPUT); w16(b, block); w16(b, force); w16(b, clampi((int)(num_or(has ? m : nullptr, "sens", 1) * 100), 0, 1000));
	w8(b, (flag_of(m, "invert_x") ? 1 : 0) | (flag_of(m, "invert_y") ? 2 : 0)); fx_send(c, id, NX_OP_INPUT, 0, b);
}
static int name_or_num(const XmodValue *m, const char *k, const char *const *names, int n, int d) {
	const XmodValue *v = X->val_get(m, k); int t = X->val_type(v);
	if (t == XV_INT || t == XV_NUM) return (int)X->val_get_num(v, d);
	if (t == XV_STR) { size_t l; const char *s = X->val_get_str(v, &l); for (int i = 0; i < n; i++) if (names[i] && !strcmp(s, names[i])) return i; }
	return d;
}
static void f_entity(XmodCall *c, void *) {       // entity(viewer|0, ent, {hide=, rendermode=, renderamt=, color=, renderfx=, scale=})   entity(viewer, ent) removes;  entity(viewer, 0) clears all
	int id = arg_int(c, 0), ent = arg_int(c, 1); const XmodValue *m = X->call_arg(c, 2); bool has = X->val_type(m) == XV_MAP;
	if (ent < 0 || ent > 4095) { X->call_error(c, "entity index out of range"); return; }
	static const char *const MODES[] = {"normal", "color", "texture", "glow", "alpha", "add"};
	static const char *const FX[] = {"none", "pulse_slow", "pulse_fast", "pulse_slow_wide", "pulse_fast_wide", "fade_slow", "fade_fast", "solid_slow", "solid_fast", "strobe_slow", "strobe_fast",
		"strobe_faster", "flicker_slow", "flicker_fast", "no_dissipation", "distort", "hologram", "dead_player", "explode", "glowshell"};
	int flags = 0; unsigned char col[4] = {255, 255, 255, 255};
	if (has) { if (flag_of(m, "hide")) flags |= 1; if (X->val_get(m, "rendermode") || X->val_get(m, "renderamt") || X->val_get(m, "color") || X->val_get(m, "renderfx") || X->val_get(m, "scale")) flags |= 2; get_color(m, "color", col); }
	std::string b; w8(b, NX_OP_ENTFX); w16(b, ent); w8(b, flags);
	w8(b, has ? clampi(name_or_num(m, "rendermode", MODES, 6, 0), 0, 5) : 0); w8(b, has ? clampi((int)num_or(m, "renderamt", 255), 0, 255) : 0);
	w8(b, col[0]); w8(b, col[1]); w8(b, col[2]); w8(b, has ? clampi(name_or_num(m, "renderfx", FX, 20, 0), 0, 30) : 0); w16(b, has ? clampi((int)(num_or(m, "scale", 0) * 100), 0, 65535) : 0);
	fx_send(c, id, NX_OP_ENTFX, ent, b);
}
static void f_shape(XmodCall *c, void *) {        // shape(player|0, id, {type="line"|"box"|"circle"|"quad"|"cylinder", ...})   shape(player, id) deletes
	int id = arg_int(c, 0), sid = arg_int(c, 1); const XmodValue *m = X->call_arg(c, 2); bool has = X->val_type(m) == XV_MAP;
	if (sid < 1 || sid > 65535) { X->call_error(c, "shape id must be 1..65535"); return; }
	int kind = 0, a[3] = {0, 0, 0}, bb[3] = {0, 0, 0}; unsigned char col[4] = {255, 255, 255, 255};
	if (has) {
		size_t l; const char *t = X->val_get_str(X->val_get(m, "type"), &l); std::string ty = t ? t : "";
		kind = ty == "line" ? NX_SH_LINE : ty == "box" ? NX_SH_BOX : ty == "circle" ? NX_SH_CIRCLE : ty == "quad" ? NX_SH_QUAD : ty == "cylinder" ? NX_SH_CYLINDER : 0;
		if (!kind) { X->call_error(c, "shape type must be line, box, circle, quad or cylinder"); return; }
		if (kind == NX_SH_LINE) { if (!get_vec(m, "from", a) || !get_vec(m, "to", bb)) { X->call_error(c, "line needs from={x,y,z} and to={x,y,z}"); return; } }
		else if (kind == NX_SH_BOX || kind == NX_SH_QUAD) { if (!get_vec(m, "mins", a) || !get_vec(m, "maxs", bb)) { X->call_error(c, "box / quad need mins={x,y,z} and maxs={x,y,z}"); return; } }
		else { if (!get_vec(m, "center", a)) { X->call_error(c, "circle / cylinder need center={x,y,z}"); return; } bb[0] = clampi((int)num_or(m, "radius", 32), 1, 32767); bb[1] = clampi((int)num_or(m, "height", 64), 0, 32767); bb[2] = clampi((int)num_or(m, "segments", 32), 6, 96); }
		get_color(m, "color", col);
	}
	int flags = (flag_of(m, "additive") ? NX_SHF_ADDITIVE : 0) | (flag_of(m, "xray") ? NX_SHF_XRAY : 0) | (flag_of(m, "fill") ? NX_SHF_FILL : 0) | (flag_of(m, "pulse") ? NX_SHF_PULSE : 0);
	std::string b; w8(b, NX_OP_SHAPE); w16(b, sid); w8(b, kind); w8(b, flags); for (int i = 0; i < 4; i++) w8(b, col[i]);
	w16(b, has ? clampi((int)num_or(m, "ent", 0), 0, 4095) : 0); for (int i = 0; i < 3; i++) w16s(b, a[i]); for (int i = 0; i < 3; i++) w16s(b, bb[i]);
	w16(b, has ? clampi((int)(num_or(m, "life", 0) * 100), 0, 65535) : 0); w8(b, has ? clampi((int)num_or(m, "width", 2), 1, 16) : 1);
	fx_send(c, id, NX_OP_SHAPE, sid, b);
}
static void f_light(XmodCall *c, void *) {        // light(player|0, id, {pos= | ent=, offset=, radius=, color=, life=})   light(player, id) removes
	int id = arg_int(c, 0), lid = arg_int(c, 1); const XmodValue *m = X->call_arg(c, 2); bool has = X->val_type(m) == XV_MAP;
	if (lid < 1 || lid > 65535) { X->call_error(c, "light id must be 1..65535"); return; }
	int pos[3] = {0, 0, 0}; unsigned char col[4] = {255, 220, 160, 255}; int ent = has ? clampi((int)num_or(m, "ent", 0), 0, 4095) : 0;
	if (has) { if (!(ent ? (get_vec(m, "offset", pos), true) : get_vec(m, "pos", pos))) { X->call_error(c, "light needs pos={x,y,z} or ent="); return; } get_color(m, "color", col); }
	std::string b; w8(b, NX_OP_LIGHT); w16(b, lid); w16(b, has ? clampi((int)num_or(m, "radius", 200), 1, 2000) : 0); w8(b, col[0]); w8(b, col[1]); w8(b, col[2]);
	w16(b, ent); for (int i = 0; i < 3; i++) w16s(b, pos[i]); w16(b, has ? clampi((int)(num_or(m, "life", 0) * 100), 0, 65535) : 0);
	fx_send(c, id, NX_OP_LIGHT, lid, b);
}
static void f_effect(XmodCall *c, void *) {       // effect(player|0, "sparks", {pos=, to=, color=, size=, count=, life=})
	int id = arg_int(c, 0); size_t l; const char *k = X->val_get_str(X->call_arg(c, 1), &l); const XmodValue *m = X->call_arg(c, 2); std::string ks = k ? k : "";
	int kind = ks == "explosion" ? NX_FX_EXPLOSION : ks == "sparks" ? NX_FX_SPARKS : ks == "teleport" ? NX_FX_TELEPORT : ks == "lava" ? NX_FX_LAVA : ks == "blob" ? NX_FX_BLOB
		: ks == "burst" ? NX_FX_BURST : ks == "implosion" ? NX_FX_IMPLOSION : ks == "beam" ? NX_FX_BEAM : 0;
	if (!kind) { X->call_error(c, "effect must be explosion, sparks, teleport, lava, blob, burst, implosion or beam"); return; }
	int a[3] = {0, 0, 0}, bb[3] = {0, 0, 0}; unsigned char col[4] = {255, 200, 80, 255};
	if (X->val_type(m) != XV_MAP || !get_vec(m, "pos", a)) { X->call_error(c, "effect needs {pos={x,y,z}}"); return; }
	get_vec(m, "to", bb); get_color(m, "color", col);
	std::string b; w8(b, NX_OP_EFFECT); w8(b, kind); for (int i = 0; i < 3; i++) w16s(b, a[i]); for (int i = 0; i < 3; i++) w16s(b, bb[i]); w8(b, col[0]); w8(b, col[1]); w8(b, col[2]);
	w8(b, clampi((int)num_or(m, "size", 16), 1, 255)); w16(b, clampi((int)num_or(m, "count", 64), 1, 2000)); w16(b, clampi((int)(num_or(m, "life", 1) * 100), 1, 6000));
	ret_int(c, each_fx(id, [&](Player &p) { q_raw(p, NX_OP_EFFECT, 0, b); }));
}
static void f_sound3d(XmodCall *c, void *) {      // sound3d(player|0, "path.wav", {pos= | ent=, volume=1, attn=0.8, pitch=100})
	int id = arg_int(c, 0); size_t l; const char *f = X->val_get_str(X->call_arg(c, 1), &l); const XmodValue *m = X->call_arg(c, 2); std::string file = f ? std::string(f, l) : "";
	if (!safe_name(file) || file.size() < 5 || file.compare(file.size() - 4, 4, ".wav")) { X->call_error(c, "sound3d: a .wav path below sound/ (letters, digits, _ - . /)"); return; }
	bool has = X->val_type(m) == XV_MAP; int pos[3] = {0, 0, 0}, ent = has ? clampi((int)num_or(m, "ent", 0), 0, 4095) : 0;
	if (has) get_vec(m, "pos", pos);
	std::string b; w8(b, NX_OP_SOUND3D); w16(b, ent); for (int i = 0; i < 3; i++) w16s(b, pos[i]);
	w8(b, clampi((int)(num_or(has ? m : nullptr, "volume", 1) * 255), 0, 255)); w8(b, clampi((int)(num_or(has ? m : nullptr, "attn", 0.8) * 64), 0, 255)); w8(b, clampi((int)num_or(has ? m : nullptr, "pitch", 100), 1, 255)); wstr(b, file);
	ret_int(c, each_fx(id, [&](Player &p) { q_raw(p, NX_OP_SOUND3D, 0, b); }));
}
// ------------------------------------------------------------------------------------------------ Nexus 3: client Lua - values, commands, Lua functions
static void nxv_put(nxcodec::W &w, const XmodValue *v, int depth) {
	int t = X->val_type(v);
	if (depth > nxcodec::NXV_MAX_DEPTH) { w.u8(nxcodec::NXV_NIL); return; }
	switch (t) {
		case XV_BOOL: w.u8(X->val_get_bool(v, 0) ? nxcodec::NXV_TRUE : nxcodec::NXV_FALSE); break;
		case XV_INT: w.integer(X->val_get_int(v, 0)); break;
		case XV_NUM: w.num(X->val_get_num(v, 0)); break;
		case XV_STR: { size_t n = 0; const char *s = X->val_get_str(v, &n); w.str(s ? s : "", s ? n : 0); break; }
		case XV_ARRAY: { size_t n = X->val_len(v); if (n > 65535) n = 65535; w.u8(nxcodec::NXV_TABLE); w.u16((unsigned)n);
			for (size_t i = 0; i < n; i++) { w.integer((int64_t)i + 1); nxv_put(w, X->val_at(v, i), depth + 1); } break; }
		case XV_MAP: { size_t n = X->val_len(v); if (n > 65535) n = 65535; w.u8(nxcodec::NXV_TABLE); w.u16((unsigned)n);
			for (size_t i = 0; i < n; i++) { const char *k = X->val_key(v, i); w.str(k ? k : "", k ? strlen(k) : 0); nxv_put(w, X->val_val(v, i), depth + 1); } break; }
		default: w.u8(nxcodec::NXV_NIL);
	}
}
static XmodValue *nxv_get(nxcodec::R &r, int depth) {
	if (++r.items > nxcodec::NXV_MAX_ITEMS || depth > nxcodec::NXV_MAX_DEPTH) { r.ok = false; return X->val_nil(); }
	int t = r.u8(); if (!r.ok) return X->val_nil();
	switch (t) {
		case nxcodec::NXV_NIL: return X->val_nil();
		case nxcodec::NXV_FALSE: return X->val_bool(0);
		case nxcodec::NXV_TRUE: return X->val_bool(1);
		case nxcodec::NXV_I32: return X->val_int((int32_t)r.u32());
		case nxcodec::NXV_I64: return X->val_int(r.i64());
		case nxcodec::NXV_F64: { double d = r.f64(); if (d != d) d = 0; return X->val_num(d); }
		case nxcodec::NXV_STR: { unsigned n = r.u16(); const char *b = nullptr; if (!r.bytes(n, &b)) return X->val_nil(); return X->val_str(b, n); }
		case nxcodec::NXV_TABLE: {
			unsigned n = r.u16(); std::vector<std::pair<std::string, XmodValue *>> kv; bool array = true; int64_t expect = 1;
			for (unsigned i = 0; i < n && r.ok; i++) {
				const unsigned char *kp = r.p; int kt = r.u8(); std::string key;
				if (kt == nxcodec::NXV_I32 || kt == nxcodec::NXV_I64) { int64_t k = kt == nxcodec::NXV_I32 ? (int32_t)r.u32() : r.i64(); if (k != expect) array = false; expect++; key = std::to_string((long long)k); }
				else if (kt == nxcodec::NXV_STR) { unsigned kn = r.u16(); const char *b = nullptr; if (!r.bytes(kn, &b)) break; key.assign(b, kn); array = false; }
				else if (kt == nxcodec::NXV_F64) { double d = r.f64(); char tmp[40]; snprintf(tmp, sizeof tmp, "%.17g", d); key = tmp; array = false; }
				else if (kt == nxcodec::NXV_TRUE || kt == nxcodec::NXV_FALSE) { key = kt == nxcodec::NXV_TRUE ? "true" : "false"; array = false; }
				else { r.ok = false; (void)kp; break; }
				XmodValue *val = nxv_get(r, depth + 1); kv.emplace_back(key, val);
			}
			XmodValue *out = array ? X->val_array() : X->val_map();
			for (auto &e : kv) { if (array) X->val_push(out, e.second); else X->val_set(out, e.first.c_str(), e.second); }
			return out;
		}
	}
	r.ok = false; return X->val_nil();
}
static std::string hex_decode(const char *h, bool &ok) {
	std::string out; size_t n = strlen(h); ok = n % 2 == 0;
	auto hv = [&](char x) { if (x >= '0' && x <= '9') return x - '0'; if (x >= 'a' && x <= 'f') return x - 'a' + 10; if (x >= 'A' && x <= 'F') return x - 'A' + 10; ok = false; return 0; };
	for (size_t i = 0; ok && i + 1 < n; i += 2) out += (char)(hv(h[i]) * 16 + hv(h[i + 1]));
	return out;
}
static void lua_status_event(int id, const Script *s, bool okk, const std::string &err) {
	XmodValue *a = X->val_array(); X->val_push(a, X->val_int(id)); X->val_push(a, X->val_cstr(s ? s->name.c_str() : "?")); X->val_push(a, X->val_bool(okk)); X->val_push(a, X->val_str(err.data(), err.size()));
	X->emit_event("nexus_lua_status", a);
}
static void lua_command(int id, Player &p, int argc) {             // nexus_lua have|need <slot> <hash>   ok <slot>   err <slot> <hex>
	std::string sub = CMD_ARGV(1); int slot = atoi(CMD_ARGV(2)); Script *s = script_by_slot(slot);
	if (!s || !p.lua.count(slot)) return;                          // unknown or already unloaded script: ignore
	if (sub == "need" && argc >= 4) {
		if ((uint32_t)strtoul(CMD_ARGV(3), nullptr, 10) != s->hash || p.lua[slot] != LS_OFFERED) return;
		p.lua[slot] = LS_SENDING; for (auto &u : p.uploads) if (u.first == slot) return;
		p.uploads.emplace_back(slot, 0);
	} else if (sub == "have") { if (p.lua[slot] == LS_OFFERED) p.lua[slot] = LS_SENDING; }
	else if (sub == "ok") { p.lua[slot] = LS_OK; p.lua_err.erase(slot); lua_status_event(id, s, true, ""); }
	else if (sub == "err" && argc >= 4) {
		bool okk = true; std::string t = hex_decode(CMD_ARGV(3), okk); if (!okk) t = "?"; if (t.size() > 300) t.resize(300);
		for (char &ch : t) if ((unsigned char)ch < 32 && ch != '\n') ch = ' ';
		p.lua[slot] = LS_ERROR; p.lua_err[slot] = t; lua_status_event(id, s, false, t);
		if (cv_debug.value) nlogf("nexus: player %d: client script '%s' failed: %s", id, s->name.c_str(), t.c_str());
	}
}
static void lua_upmsg(int id, Player &p) {                          // nexus_lm <flags> <hex>
	int flags = atoi(CMD_ARGV(1)); bool okk = true; std::string piece = hex_decode(CMD_ARGV(2), okk);
	if (!okk || piece.size() > NEXUS_LUA_PIECE) { p.up.clear(); p.up_open = false; return; }
	if (flags & 1) { p.up.clear(); p.up_open = true; }
	if (!p.up_open) return;
	if (p.up.size() + piece.size() > NEXUS_LUA_MAX_UPMSG + 64) { p.up.clear(); p.up_open = false; return; }
	p.up += piece; if (!(flags & 2)) return;
	p.up_open = false; std::string m; m.swap(p.up);
	float now = gpGlobals->time; if (now - p.up_window >= 1.0f || now < p.up_window) { p.up_window = now; p.up_count = 0; }
	if (++p.up_count > 40) return;                                   // max 40 messages per second per player
	if (m.empty()) return; size_t nl = (unsigned char)m[0]; if (nl == 0 || nl > 31 || m.size() < 1 + nl) return;
	std::string name = m.substr(1, nl); if (!safe_name(name)) return;
	nxcodec::R r{(const unsigned char *)m.data() + 1 + nl, (const unsigned char *)m.data() + m.size()};
	XmodValue *v = nxv_get(r, 0); if (!r.ok || r.p != r.e) { X->val_free(v); return; }
	XmodValue *a = X->val_array(); X->val_push(a, X->val_int(id)); X->val_push(a, X->val_cstr(name.c_str())); X->val_push(a, v);
	X->emit_event("nexus_lua_msg", a);
}
static bool script_name_ok(const std::string &n) {
	if (n.empty() || n.size() > 47) return false;
	for (char c : n) if (!(isalnum((unsigned char)c) || c == '_' || c == '-' || c == '.')) return false;
	return true;
}
static void f_lua_add(XmodCall *c, void *) {          // lua_add(name, source) -> slot   (syntax checked here; sent to every Lua client, now and on join)
	size_t nn = 0, sn = 0; const char *n = X->val_get_str(X->call_arg(c, 0), &nn), *src = X->val_get_str(X->call_arg(c, 1), &sn);
	std::string name = n ? std::string(n, nn) : "";
	if (!script_name_ok(name) || !src) { X->call_error(c, "usage: xmod.nexus.lua_add(name, source)   name: [A-Za-z0-9_.-], max 47 chars"); return; }
	if (sn > NEXUS_LUA_MAX_SCRIPT) { X->call_error(c, "client script is too big (max 512 KB)"); return; }
	if (sn >= 4 && !memcmp(src, "\x1bLua", 4)) { X->call_error(c, "client scripts must be Lua source text, not bytecode"); return; }
	int top = lua_gettop(L); std::string chunk = "=" + name;
	if (luaL_loadbufferx(L, src, sn, chunk.c_str(), "t") != LUA_OK) { std::string e = lua_tostring(L, -1) ? lua_tostring(L, -1) : "syntax error"; lua_settop(L, top); e = "client script " + e; X->call_error(c, e.c_str()); return; }
	lua_settop(L, top);
	uint32_t h = nxcodec::fnv1a(src, sn);
	Script *old = script_by_name(name);
	if (old && old->hash == h && old->raw.size() == sn) { old->stale = false; ret_int(c, old->slot); return; }
	size_t total = sn; for (auto &s : g_scripts) if (&s != old) total += s.raw.size();
	if (total > NEXUS_LUA_MAX_TOTAL) { X->call_error(c, "all client scripts together may not exceed 2 MB"); return; }
	if (!old && g_scripts.size() >= NEXUS_LUA_MAX_SCRIPTS) { X->call_error(c, "too many client scripts (max 64)"); return; }
	if (g_next_slot > 65000) g_next_slot = 1;
	Script ns; ns.name = name; ns.raw.assign(src, sn); ns.hash = h; ns.slot = g_next_slot++;
	std::string pk = nxcodec::lz_pack(ns.raw); if (pk.size() < ns.raw.size()) { ns.packed.swap(pk); ns.lz = true; } else ns.packed = ns.raw;
	if (old) { int os = old->slot; for (int i = 1; i <= 32; i++) if (g_pl[i].state == ST_READY) lua_unload_on(g_pl[i], os); *old = ns; }
	else g_scripts.push_back(ns);
	Script *s = script_by_name(name);
	for (int i = 1; i <= 32; i++) if (g_pl[i].state == ST_READY) lua_offer_to(g_pl[i], *s);
	if (cv_debug.value) nlogf("nexus: client script '%s' (slot %d, %zu bytes, %zu packed)", name.c_str(), s->slot, s->raw.size(), s->packed.size());
	ret_int(c, s->slot);
}
static void f_lua_remove(XmodCall *c, void *) {
	size_t nn = 0; const char *n = X->val_get_str(X->call_arg(c, 0), &nn); std::string name = n ? std::string(n, nn) : "";
	for (size_t i = 0; i < g_scripts.size(); i++) if (g_scripts[i].name == name) {
		int slot = g_scripts[i].slot; g_scripts.erase(g_scripts.begin() + (long)i);
		for (int k = 1; k <= 32; k++) if (g_pl[k].state == ST_READY) lua_unload_on(g_pl[k], slot);
		X->call_return(c, X->val_bool(1)); return;
	}
	X->call_return(c, X->val_bool(0));
}
static void f_lua_list(XmodCall *c, void *) {
	XmodValue *a = X->val_array();
	for (auto &s : g_scripts) { XmodValue *m = X->val_map(); X->val_set(m, "name", X->val_cstr(s.name.c_str())); X->val_set(m, "slot", X->val_int(s.slot));
		X->val_set(m, "size", X->val_int((int64_t)s.raw.size())); X->val_set(m, "packed", X->val_int((int64_t)s.packed.size())); X->val_set(m, "hash", X->val_int(s.hash)); X->val_push(a, m); }
	X->call_return(c, a);
}
static void f_lua_send(XmodCall *c, void *) {         // lua_send(player|0, name, value) -> players addressed   (delivered to nx.receive(name) on the client)
	int id = arg_int(c, 0); size_t nn = 0; const char *n = X->val_get_str(X->call_arg(c, 1), &nn); std::string name = n ? std::string(n, nn) : "";
	if (!safe_name(name) || name.size() > 31) { X->call_error(c, "usage: xmod.nexus.lua_send(player, name, value)   name: [a-zA-Z0-9_./-], max 31 chars"); return; }
	nxcodec::W w; nxv_put(w, X->call_arg(c, 2), 0);
	if (w.b.size() > NEXUS_LUA_MAX_MSG) { X->call_error(c, "message is too big (max 16 KB encoded)"); return; }
	std::vector<std::string> pieces; size_t pos = 0; bool first = true;
	do { size_t take = w.b.size() - pos; size_t room = first ? 150 - name.size() : 170; if (take > room) take = room;
		std::string b; w8(b, NX_OP_LUA); w8(b, NX_LUA_MSG); w8(b, (first ? 1 : 0) | (pos + take >= w.b.size() ? 2 : 0)); if (first) wstr(b, name); wstr(b, w.b.substr(pos, take));
		pieces.push_back(b); pos += take; first = false; } while (pos < w.b.size());
	int n2 = 0;
	for (int i = (id == 0 ? 1 : id); i <= (id == 0 ? 32 : id) && i >= 1 && i <= 32; i++) { Player &p = g_pl[i];
		if (p.state != ST_READY || !(p.caps & NX_CAP_LUA)) continue;
		if (p.q.size() + pieces.size() > 4000) { p.dropped++; continue; }
		for (auto &b : pieces) { Op op; op.kind = NX_OP_LUA; op.id = 0; op.raw = b; p.q.push_back(op); } n2++; }
	ret_int(c, n2);
}
static void f_lua_status(XmodCall *c, void *) {       // lua_status(player) -> {enabled=bool, scripts={name = "loading"|"ok"|"error: ..."}}
	int id = arg_int(c, 0); if (id < 1 || id > 32 || g_pl[id].state != ST_READY) return;
	Player &p = g_pl[id]; XmodValue *m = X->val_map(), *sc = X->val_map(); X->val_set(m, "enabled", X->val_bool(p.caps & NX_CAP_LUA));
	for (auto &kv : p.lua) { Script *s = script_by_slot(kv.first); if (!s) continue;
		std::string st = kv.second == LS_OK ? "ok" : kv.second == LS_ERROR ? "error: " + p.lua_err[kv.first] : "loading";
		X->val_set(sc, s->name.c_str(), X->val_cstr(st.c_str())); }
	X->val_set(m, "scripts", sc); X->call_return(c, m);
}
static bool g_reloading = false;
void nexus_reload_begin() { g_reloading = true; for (auto &s : g_scripts) s.stale = true; }
void nexus_reload_end() {                                          // scripts nobody added again during `xmod reload` are gone
	g_reloading = false;
	for (size_t i = 0; i < g_scripts.size();) { if (!g_scripts[i].stale) { i++; continue; }
		int slot = g_scripts[i].slot; g_scripts.erase(g_scripts.begin() + (long)i);
		for (int k = 1; k <= 32; k++) if (g_pl[k].state == ST_READY) lua_unload_on(g_pl[k], slot); }
}
// ------------------------------------------------------------------------------------------------ called by xmod (main.cpp)
void nexus_attach() {
	X = xmod_get_api(XMOD_EXT_ABI); if (!X) { xerr("nexus: extension API unavailable"); return; }
	g_ext = X->ext_register("nexus", NEXUS_VERSION);
	if (!g_ext) { xerr("nexus: an older standalone nexus_mm is loaded - remove its line from addons/metamod/plugins.ini (Nexus is built into xmod now)"); X = nullptr; return; }
	bool ok = X->register_func(g_ext, "nexus", "has", f_has, nullptr) && X->register_func(g_ext, "nexus", "info", f_info, nullptr) && X->register_func(g_ext, "nexus", "players", f_players, nullptr)
		&& X->register_func(g_ext, "nexus", "set", f_set, nullptr) && X->register_func(g_ext, "nexus", "del", f_del, nullptr) && X->register_func(g_ext, "nexus", "clear", f_clear, nullptr)
		&& X->register_func(g_ext, "nexus", "anim", f_anim, nullptr) && X->register_func(g_ext, "nexus", "keys", f_keys, nullptr) && X->register_func(g_ext, "nexus", "cursor", f_cursor, nullptr)
		&& X->register_func(g_ext, "nexus", "sound", f_sound, nullptr) && X->register_func(g_ext, "nexus", "stats", f_stats, nullptr)
		&& X->register_func(g_ext, "nexus", "camera", f_camera, nullptr) && X->register_func(g_ext, "nexus", "music", f_music, nullptr)
		&& X->register_func(g_ext, "nexus", "send", f_send, nullptr) && X->register_func(g_ext, "nexus", "reset", f_reset, nullptr)
		&& X->register_func(g_ext, "nexus", "open_url", f_open_url, nullptr)
		&& X->register_func(g_ext, "nexus", "fov", f_fov, nullptr) && X->register_func(g_ext, "nexus", "shake", f_shake, nullptr) && X->register_func(g_ext, "nexus", "sway", f_sway, nullptr)
		&& X->register_func(g_ext, "nexus", "punch", f_punch, nullptr) && X->register_func(g_ext, "nexus", "input", f_input, nullptr) && X->register_func(g_ext, "nexus", "entity", f_entity, nullptr)
		&& X->register_func(g_ext, "nexus", "shape", f_shape, nullptr) && X->register_func(g_ext, "nexus", "light", f_light, nullptr) && X->register_func(g_ext, "nexus", "effect", f_effect, nullptr)
		&& X->register_func(g_ext, "nexus", "sound3d", f_sound3d, nullptr)
		&& X->register_func(g_ext, "nexus", "lua_add", f_lua_add, nullptr) && X->register_func(g_ext, "nexus", "lua_remove", f_lua_remove, nullptr)
		&& X->register_func(g_ext, "nexus", "lua_list", f_lua_list, nullptr) && X->register_func(g_ext, "nexus", "lua_send", f_lua_send, nullptr)
		&& X->register_func(g_ext, "nexus", "lua_status", f_lua_status, nullptr);
	if (!ok) { X->ext_unregister(g_ext); g_ext = nullptr; X = nullptr; return; }
	if (g_engfuncs.pfnCVarGetPointer && g_engfuncs.pfnCVarRegister) {
		if (!g_engfuncs.pfnCVarGetPointer("nexus_rate")) g_engfuncs.pfnCVarRegister(&cv_rate);
		if (!g_engfuncs.pfnCVarGetPointer("nexus_debug")) g_engfuncs.pfnCVarRegister(&cv_debug);
	}
	static bool cmd_added = false; if (!cmd_added && g_engfuncs.pfnAddServerCommand) { cmd_added = true; g_engfuncs.pfnAddServerCommand((char *)"nexus", svr_nexus); }
	g_msgid = g_engfuncs.pfnRegUserMsg ? g_engfuncs.pfnRegUserMsg(NEXUS_MSG_NAME, -1) : 0;   // clients learn about it when they connect
	nlogf("nexus %s ready (protocol %d, message id %d)", NEXUS_VERSION, NEXUS_PROTO, g_msgid);
}
void nexus_detach() {
	if (g_ext) { for (int i = 1; i <= 32; i++) { Player &p = g_pl[i]; if (p.state == ST_READY) { edict_t *e = ent_of(i); std::string b; w8(b, NX_OP_RESET); if (e) send_blob(e, b); } p = Player(); }
		X->ext_unregister(g_ext); g_ext = nullptr; }
	X = nullptr;
}
