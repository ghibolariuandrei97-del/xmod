// ================================================================================================ Nexus 3: client Lua ("NexusScript")
// Included by nexus_client.cpp (inside namespace nxc): it uses the session, the drawing back ends and the effect state above.
//
// The server sends Lua source text; it runs here in a sandbox built for code the player did not write:
//   * no io / os.execute / package / debug / dofile / loadfile / string.dump / bytecode: only text chunks are ever loaded
//   * the only way out of the sandbox is the API below: drawing, input (game keys only), local sounds, particles, reading the
//     entities this client already knows, a 64 KB key/value store per server, and messages to the server it came from
//   * no console commands, no cvars, no files except that store, no network except the server connection
//   * memory limit (nexus_lua_mem MB), CPU limit per call (a watchdog in the Lua VM), errors isolated per script,
//     a script that keeps failing is switched off; no __gc finalizers, so nothing can run outside a guarded call
//   * the player decides: nexus_lua 0 = never run server scripts (the server is told this client has no Lua)
namespace nxl {
static cvar_t *cv_lua = nullptr, *cv_mem = nullptr, *cv_ms = nullptr, *cv_store = nullptr;
struct Script { int slot = 0; uint32_t hash = 0; size_t raw = 0, packed = 0; bool lz = false; std::string name, buf, err; size_t got = 0; int state = 0; int env = LUA_NOREF, ret = LUA_NOREF; int errors = 0; double cpu = 0; };
enum { SC_WAIT = 0, SC_READY, SC_RUN, SC_FAIL, SC_GONE };
static std::vector<Script> g_sc;
static std::unordered_map<uint32_t, std::string> g_cache; static size_t g_cache_bytes = 0;     // downloaded sources, for the whole game session
static lua_State *Ls = nullptr; static size_t g_mem = 0, g_mem_limit = 48u << 20; static bool g_mem_hit = false;
static double g_deadline = 0, g_budget = 10; static int g_cur = 0;                                         // slot of the script whose code runs now
struct Handler { int slot, ref; };
static std::unordered_map<std::string, std::vector<Handler>> g_ev;
struct Timer { int id, slot, ref; double at, every; bool dead; };
static std::vector<Timer> g_timers; static int g_timer_id = 0;
static std::deque<std::string> g_out;                                                     // commands for the server (never dropped, paced by server_cmd)
static std::vector<std::pair<std::string, std::string>> g_pending; static size_t g_pending_bytes = 0;   // messages that came before every script ran
static std::string g_in_name, g_in; static bool g_in_open = false;
static bool g_drawing2d = false, g_drawing3d = false, g_cursor = false, g_text = false, g_shift = false; static unsigned char g_down[256];
static int g_block = 0, g_force = 0; static double g_last_frame = 0, g_frametime = 0; static int g_last_w = 0, g_last_h = 0;
static int g_print_n = 0; static double g_print_t = 0; static int g_up_n = 0, g_up_bytes = 0; static double g_up_t = 0;
static std::map<std::string, std::string> g_store; static bool g_store_dirty = false, g_store_loaded = false; static std::string g_store_file; static double g_store_saved = 0;
static float g_view_ang[3] = {0, 0, 0}, g_fov = 90;
static bool enabled() { return cv_lua && cv_lua->value != 0 && nxc::enabled(); }
static bool active() { return Ls != nullptr; }
static Script *by_slot(int slot) { for (auto &s : g_sc) if (s.slot == slot) return &s; return nullptr; }
static const char *cur_name() { Script *s = by_slot(g_cur); return s ? s->name.c_str() : "?"; }

static void out_cmd(const std::string &c) { if (g_out.size() < 512) g_out.push_back(c); }
static std::string hex(const std::string &b) { static const char H[] = "0123456789abcdef"; std::string o; for (unsigned char c : b) { o += H[c >> 4]; o += H[c & 15]; } return o; }
static void report(Script &s, bool okk, const std::string &err) {
	char b[64]; if (okk) { snprintf(b, sizeof b, "nexus_lua ok %d", s.slot); out_cmd(b); return; }
	std::string e = err.size() > 200 ? err.substr(0, 200) : err; snprintf(b, sizeof b, "nexus_lua err %d ", s.slot); out_cmd(b + hex(e.empty() ? std::string("?") : e));
}

// ---------------------------------------------------------------- memory and time limits
static void *l_alloc(void *, void *ptr, size_t osize, size_t nsize) {
	if (nsize == 0) { if (ptr) { free(ptr); g_mem -= osize; } return nullptr; }
	size_t old = ptr ? osize : 0;
	if (nsize > old && g_mem + (nsize - old) > g_mem_limit) { g_mem_hit = true; return nullptr; }
	void *p = realloc(ptr, nsize); if (!p) return nullptr;
	g_mem = g_mem - old + nsize; return p;
}
static void l_hook(lua_State *L, lua_Debug *) {
	if (g_deadline > 0 && nxp::real_now() > g_deadline) { lua_sethook(L, l_hook, LUA_MASKCOUNT, 1); luaL_error(L, "script took too long (more than %d ms in one call)", (int)g_budget); }
}
static void match_tick(lua_State *L) { if (L == Ls || Ls) l_hook(L, nullptr); }
static void arm(double ms) { g_budget = ms; g_deadline = nxp::real_now() + ms / 1000.0; if (Ls) lua_sethook(Ls, l_hook, LUA_MASKCOUNT, 1000); }
static double call_ms() { double v = cv_ms ? cv_ms->value : 10; return v < 2 ? 2 : v > 100 ? 100 : v; }

// ---------------------------------------------------------------- values: colours, vectors, NXV
static float clamp01(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
static const struct { const char *n; unsigned char c[3]; } CNAMES[] = {{"white", {255, 255, 255}}, {"black", {0, 0, 0}}, {"red", {255, 64, 64}}, {"green", {80, 255, 80}}, {"blue", {90, 140, 255}},
	{"yellow", {255, 230, 50}}, {"orange", {255, 153, 38}}, {"cyan", {76, 255, 255}}, {"magenta", {255, 102, 255}}, {"gray", {153, 153, 153}}, {"grey", {153, 153, 153}}, {"gold", {255, 200, 60}},
	{"ct", {153, 204, 255}}, {"t", {255, 63, 63}}, {"spec", {204, 204, 204}}};
// colour at idx: {r,g,b[,a]} (0-255), 0xRRGGBBAA, "#rrggbb[aa]" or a name. nil -> def.
static void get_color(lua_State *L, int idx, float *c, const float *def) {
	int t = lua_type(L, idx);
	if (t == LUA_TNONE || t == LUA_TNIL) { memcpy(c, def, sizeof(float) * 4); return; }
	if (t == LUA_TTABLE) { for (int i = 0; i < 4; i++) { lua_rawgeti(L, idx, i + 1); c[i] = lua_isnumber(L, -1) ? clamp01((float)lua_tonumber(L, -1) / 255.0f) : (i == 3 ? 1.0f : def[i]); lua_pop(L, 1); } return; }
	if (t == LUA_TNUMBER) { lua_Integer v = lua_tointeger(L, idx); for (int i = 0; i < 4; i++) c[i] = ((v >> (24 - 8 * i)) & 255) / 255.0f; return; }
	if (t == LUA_TSTRING) {
		const char *s = lua_tostring(L, idx);
		if (s[0] == '#') { size_t n = strlen(s + 1); unsigned v = (unsigned)strtoul(s + 1, nullptr, 16);
			if (n == 6) { c[0] = ((v >> 16) & 255) / 255.0f; c[1] = ((v >> 8) & 255) / 255.0f; c[2] = (v & 255) / 255.0f; c[3] = 1; return; }
			if (n == 8) { c[0] = ((v >> 24) & 255) / 255.0f; c[1] = ((v >> 16) & 255) / 255.0f; c[2] = ((v >> 8) & 255) / 255.0f; c[3] = (v & 255) / 255.0f; return; } }
		for (auto &cn : CNAMES) if (!strcmp(cn.n, s)) { for (int i = 0; i < 3; i++) c[i] = cn.c[i] / 255.0f; c[3] = 1; return; }
	}
	luaL_argerror(L, idx, "colour expected ({r,g,b,a}, 0xRRGGBBAA, \"#rrggbb\" or a name)");
}
static const float WHITE[4] = {1, 1, 1, 1};
static void get_vec(lua_State *L, int idx, float *v) {
	luaL_checktype(L, idx, LUA_TTABLE);
	for (int i = 0; i < 3; i++) { lua_rawgeti(L, idx, i + 1); if (lua_isnil(L, -1)) { lua_pop(L, 1); lua_getfield(L, idx, i == 0 ? "x" : i == 1 ? "y" : "z"); } v[i] = (float)luaL_optnumber(L, -1, 0); lua_pop(L, 1); }
}
static double opt_field(lua_State *L, int idx, const char *k, double d) { if (lua_type(L, idx) != LUA_TTABLE) return d; lua_getfield(L, idx, k); double v = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : d; lua_pop(L, 1); return v; }
static bool opt_bool(lua_State *L, int idx, const char *k, bool d) { if (lua_type(L, idx) != LUA_TTABLE) return d; lua_getfield(L, idx, k); bool v = lua_isnil(L, -1) ? d : lua_toboolean(L, -1) != 0; lua_pop(L, 1); return v; }
static std::string opt_str(lua_State *L, int idx, const char *k, const char *d) { if (lua_type(L, idx) != LUA_TTABLE) return d; lua_getfield(L, idx, k); std::string v = lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : d; lua_pop(L, 1); return v; }

static void nxv_put(lua_State *L, int idx, nxcodec::W &w, int depth, int &items) {
	idx = lua_absindex(L, idx);
	if (++items > nxcodec::NXV_MAX_ITEMS) luaL_error(L, "value has too many items");
	switch (lua_type(L, idx)) {
		case LUA_TNIL: w.u8(nxcodec::NXV_NIL); break;
		case LUA_TBOOLEAN: w.u8(lua_toboolean(L, idx) ? nxcodec::NXV_TRUE : nxcodec::NXV_FALSE); break;
		case LUA_TNUMBER: if (lua_isinteger(L, idx)) w.integer(lua_tointeger(L, idx)); else w.num(lua_tonumber(L, idx)); break;
		case LUA_TSTRING: { size_t n; const char *s = lua_tolstring(L, idx, &n); if (n > 65535) luaL_error(L, "string too long for a message (max 65535 bytes)"); w.str(s, n); break; }
		case LUA_TTABLE: {
			if (depth >= nxcodec::NXV_MAX_DEPTH) luaL_error(L, "table nested too deeply (max %d)", (int)nxcodec::NXV_MAX_DEPTH);
			size_t count_pos = w.b.size(); w.u8(nxcodec::NXV_TABLE); w.u16(0); unsigned n = 0;
			lua_pushnil(L);
			while (lua_next(L, idx)) {
				int kt = lua_type(L, -2);
				if (kt == LUA_TSTRING || kt == LUA_TNUMBER || kt == LUA_TBOOLEAN) { if (++n > 65535) luaL_error(L, "table too big"); nxv_put(L, -2, w, depth + 1, items); nxv_put(L, -1, w, depth + 1, items); }
				lua_pop(L, 1);
			}
			w.b[count_pos + 1] = (char)(n & 255); w.b[count_pos + 2] = (char)(n >> 8); break;
		}
		default: luaL_error(L, "cannot send a %s (only nil, booleans, numbers, strings and tables)", luaL_typename(L, idx));
	}
}
static bool nxv_push(lua_State *L, nxcodec::R &r, int depth) {
	if (++r.items > nxcodec::NXV_MAX_ITEMS || depth > nxcodec::NXV_MAX_DEPTH) return false;
	luaL_checkstack(L, 4, "value too deep");
	int t = r.u8(); if (!r.ok) return false;
	switch (t) {
		case nxcodec::NXV_NIL: lua_pushnil(L); return true;
		case nxcodec::NXV_FALSE: lua_pushboolean(L, 0); return true;
		case nxcodec::NXV_TRUE: lua_pushboolean(L, 1); return true;
		case nxcodec::NXV_I32: lua_pushinteger(L, (int32_t)r.u32()); return r.ok;
		case nxcodec::NXV_I64: lua_pushinteger(L, (lua_Integer)r.i64()); return r.ok;
		case nxcodec::NXV_F64: lua_pushnumber(L, r.f64()); return r.ok;
		case nxcodec::NXV_STR: { unsigned n = r.u16(); const char *b = nullptr; if (!r.bytes(n, &b)) return false; lua_pushlstring(L, b, n); return true; }
		case nxcodec::NXV_TABLE: {
			unsigned n = r.u16(); if (!r.ok) return false; lua_createtable(L, 0, n > 64 ? 64 : (int)n);
			for (unsigned i = 0; i < n; i++) {
				if (!nxv_push(L, r, depth + 1)) return false;
				if (lua_isnil(L, -1) || (lua_type(L, -1) == LUA_TNUMBER && lua_tonumber(L, -1) != lua_tonumber(L, -1))) { lua_pop(L, 1); if (!nxv_push(L, r, depth + 1)) return false; lua_pop(L, 1); continue; }
				if (!nxv_push(L, r, depth + 1)) return false;
				lua_rawset(L, -3);
			}
			return true;
		}
	}
	return false;
}

// ---------------------------------------------------------------- calling script code
// every entry into the Lua state goes through lua_pcall: an allocation can fail anywhere, and must never reach the panic handler
static int g_fail_limit = 25;
static void unhook_script(int slot);
static void script_error(int slot, const char *what, const char *msg) {
	Script *s = by_slot(slot); std::string m = msg ? msg : "?";
	bool mem = g_mem_hit; if (mem) { m += " (memory limit nexus_lua_mem reached)"; g_mem_hit = false; }
	conf("[nexus lua] %s: %s: %s\n", s ? s->name.c_str() : "?", what, m.c_str());
	if (s) s->err = m;
	if (!s || s->state != SC_RUN || !strcmp(what, "start")) return;      // a start error is reported once, by try_run
	s->errors++; if (s->errors <= 3) report(*s, false, std::string(what) + ": " + m);
	if (mem) s->errors = g_fail_limit;      // memory is shared by all scripts: one that hits the cap is switched off at once, so it cannot starve the others
	if (s->errors >= g_fail_limit) { conf("[nexus lua] %s: %d errors - script stopped\n", s->name.c_str(), s->errors); s->state = SC_FAIL; s->err = m; unhook_script(slot); report(*s, false, "stopped after " + std::to_string(s->errors) + " errors: " + m); }
}
static int traceback(lua_State *L) { const char *m = lua_tostring(L, 1); luaL_traceback(L, L, m ? m : "error", 1); return 1; }
// calls the function on the stack top (below it: nothing of ours) with n args; slot = owner. Results are discarded except the first (returned as bool).
static bool pcall_fn(int slot, int nargs, const char *what, bool *ret_true = nullptr, double budget_ms = 0, int *keep_ref = nullptr) {
	lua_State *L = Ls; int base = lua_gettop(L) - nargs; lua_pushcfunction(L, traceback); lua_insert(L, base);
	g_mem_hit = false;
	int prev = g_cur; g_cur = slot; double t0 = nxp::real_now(); double prev_dl = g_deadline; arm(budget_ms > 0 ? budget_ms : call_ms());
	int r = lua_pcall(L, nargs, 1, base);
	g_deadline = prev_dl; if (prev_dl > 0) lua_sethook(L, l_hook, LUA_MASKCOUNT, 1000); g_cur = prev;
	Script *s = by_slot(slot); if (s) s->cpu += nxp::real_now() - t0;
	if (r != LUA_OK) { script_error(slot, what, lua_tostring(L, -1)); lua_settop(L, base - 1); return false; }
	if (ret_true) *ret_true = lua_toboolean(L, -1) != 0;
	if (keep_ref && !lua_isnil(L, -1)) { lua_pushvalue(L, -1); *keep_ref = luaL_ref(L, LUA_REGISTRYINDEX); }
	lua_settop(L, base - 1); return true;
}
typedef void (*ArgPush)(lua_State *L, void *ud);
// event dispatch: every handler of `ev`, each in its own guarded call. Returns true if one returned true.
struct Disp { const char *ev; int nargs; ArgPush push; void *ud; bool any_true; };
static int disp_body(lua_State *L) {
	Disp *d = (Disp *)lua_touserdata(L, 1); lua_settop(L, 0);
	auto it = g_ev.find(d->ev); if (it == g_ev.end()) return 0;
	std::vector<Handler> hs = it->second;
	for (auto &h : hs) {
		Script *s = by_slot(h.slot); if (!s || s->state != SC_RUN) continue;
		lua_rawgeti(L, LUA_REGISTRYINDEX, h.ref); if (d->push) d->push(L, d->ud);
		bool rt = false; pcall_fn(h.slot, d->nargs, d->ev, &rt); if (rt) d->any_true = true;
	}
	return 0;
}
static bool dispatch(const char *ev, int nargs, ArgPush push, void *ud) {
	if (!Ls) return false; auto it = g_ev.find(ev); if (it == g_ev.end() || it->second.empty()) return false;
	Disp d{ev, nargs, push, ud, false};
	lua_pushcfunction(Ls, disp_body); lua_pushlightuserdata(Ls, &d);
	if (lua_pcall(Ls, 1, 0, 0) != LUA_OK) { conf("[nexus lua] %s\n", lua_tostring(Ls, -1)); lua_pop(Ls, 1); }
	return d.any_true;
}
static void unhook_script(int slot) {
	for (auto &kv : g_ev) for (size_t i = 0; i < kv.second.size();) { if (kv.second[i].slot == slot) { luaL_unref(Ls, LUA_REGISTRYINDEX, kv.second[i].ref); kv.second.erase(kv.second.begin() + (long)i); } else i++; }
	for (auto &t : g_timers) if (t.slot == slot && !t.dead) { t.dead = true; luaL_unref(Ls, LUA_REGISTRYINDEX, t.ref); }
}

struct CallRef { int ref, slot; const char *what; };
static int callref_body(lua_State *L) { CallRef *c = (CallRef *)lua_touserdata(L, 1); lua_settop(L, 0); lua_rawgeti(L, LUA_REGISTRYINDEX, c->ref); pcall_fn(c->slot, 0, c->what); return 0; }
static void call_ref(int ref, int slot, const char *what) { CallRef c{ref, slot, what}; lua_pushcfunction(Ls, callref_body); lua_pushlightuserdata(Ls, &c); if (lua_pcall(Ls, 1, 0, 0) != LUA_OK) lua_pop(Ls, 1); }

// ---------------------------------------------------------------- the API: nx
static int api_slot(lua_State *L) { (void)L; return g_cur; }
static int nx_on(lua_State *L) {
	const char *ev = luaL_checkstring(L, 1); luaL_checktype(L, 2, LUA_TFUNCTION);
	if (strlen(ev) > 48) return luaL_argerror(L, 1, "event name too long");
	size_t total = 0; for (auto &kv : g_ev) total += kv.second.size(); if (total > 4000) return luaL_error(L, "too many event handlers");
	lua_pushvalue(L, 2); int ref = luaL_ref(L, LUA_REGISTRYINDEX); g_ev[ev].push_back(Handler{api_slot(L), ref}); return 0;
}
static int nx_off(lua_State *L) {
	const char *ev = luaL_checkstring(L, 1); auto it = g_ev.find(ev); if (it == g_ev.end()) return 0;
	for (size_t i = 0; i < it->second.size();) {
		lua_rawgeti(L, LUA_REGISTRYINDEX, it->second[i].ref); bool same = lua_rawequal(L, -1, 2); lua_pop(L, 1);
		if (same && it->second[i].slot == g_cur) { luaL_unref(L, LUA_REGISTRYINDEX, it->second[i].ref); it->second.erase(it->second.begin() + (long)i); } else i++;
	}
	return 0;
}
static int nx_receive(lua_State *L) {
	const char *n = luaL_checkstring(L, 1); luaL_checktype(L, 2, LUA_TFUNCTION); if (strlen(n) > 31) return luaL_argerror(L, 1, "name too long (max 31)");
	std::string ev = std::string("net:") + n; lua_pushstring(L, ev.c_str()); lua_replace(L, 1); return nx_on(L);
}
static int nx_send(lua_State *L) {                                   // nx.send(name, value) -> true | false (rate limit)
	size_t nl; const char *n = luaL_checklstring(L, 1, &nl); if (nl == 0 || nl > 31 || !safe_name(n)) return luaL_argerror(L, 1, "name: [a-zA-Z0-9_./-], 1..31 characters");
	nxcodec::W w; w.u8((int)nl); w.b.append(n, nl); int items = 0; nxv_put(L, 2, w, 0, items);
	if (w.b.size() > NEXUS_LUA_MAX_UPMSG) return luaL_error(L, "message too big (max %d bytes encoded)", NEXUS_LUA_MAX_UPMSG);
	double now = nxp::now(); if (now - g_up_t >= 1.0 || now < g_up_t) { g_up_t = now; g_up_n = 0; g_up_bytes = 0; }
	if (g_up_n >= 20 || g_up_bytes + (int)w.b.size() > 4096) { lua_pushboolean(L, 0); return 1; }
	g_up_n++; g_up_bytes += (int)w.b.size();
	for (size_t pos = 0; pos < w.b.size(); pos += NEXUS_LUA_PIECE) {
		size_t take = w.b.size() - pos < NEXUS_LUA_PIECE ? w.b.size() - pos : NEXUS_LUA_PIECE; int fl = (pos == 0 ? 1 : 0) | (pos + take >= w.b.size() ? 2 : 0);
		out_cmd("nexus_lm " + std::to_string(fl) + " " + hex(w.b.substr(pos, take)));
	}
	lua_pushboolean(L, 1); return 1;
}
static int nx_print(lua_State *L) {
	double now = nxp::now(); if (now - g_print_t >= 1.0) { g_print_t = now; g_print_n = 0; } if (++g_print_n > 20) return 0;
	std::string line; int n = lua_gettop(L);
	for (int i = 1; i <= n; i++) { size_t l; const char *s = luaL_tolstring(L, i, &l); if (i > 1) line += "\t"; line.append(s, l > 400 ? 400 : l); lua_pop(L, 1); if (line.size() > 600) break; }
	for (char &c : line) if ((unsigned char)c < 32 && c != '\t') c = ' ';
	conf("[%s] %s\n", cur_name(), line.c_str()); return 0;
}
static int nx_time(lua_State *L) { lua_pushnumber(L, nxp::now()); return 1; }
static int nx_frametime(lua_State *L) { lua_pushnumber(L, g_frametime); return 1; }
static int nx_screen(lua_State *L) { lua_pushinteger(L, g_w); lua_pushinteger(L, g_h); lua_pushnumber(L, g_unit); return 3; }
static int nx_gl(lua_State *L) { lua_pushboolean(L, nxr::available()); return 1; }
static int nx_mem(lua_State *L) { lua_pushnumber(L, g_mem / 1024.0); lua_pushnumber(L, g_mem_limit / 1024.0); return 2; }
static int nx_script(lua_State *L) { lua_pushstring(L, cur_name()); return 1; }
static int add_timer(lua_State *L, bool repeat) {
	double d = luaL_checknumber(L, 1); luaL_checktype(L, 2, LUA_TFUNCTION); if (d < 0) d = 0; if (repeat && d < 0.01) d = 0.01;
	int live = 0; for (auto &t : g_timers) if (!t.dead) live++; if (live >= 512) return luaL_error(L, "too many timers (512)");
	lua_pushvalue(L, 2); int ref = luaL_ref(L, LUA_REGISTRYINDEX); Timer t{++g_timer_id, g_cur, ref, nxp::now() + d, repeat ? d : 0, false}; g_timers.push_back(t);
	lua_pushinteger(L, t.id); return 1;
}
static int nx_timer(lua_State *L) { return add_timer(L, false); }
static int nx_every(lua_State *L) { return add_timer(L, true); }
static int nx_cancel(lua_State *L) { lua_Integer id = luaL_checkinteger(L, 1); for (auto &t : g_timers) if (t.id == id && !t.dead && t.slot == g_cur) { t.dead = true; luaL_unref(L, LUA_REGISTRYINDEX, t.ref); } return 0; }
static int nx_require(lua_State *L) {
	const char *n = luaL_checkstring(L, 1);
	for (auto &s : g_sc) if (s.name == n) {
		if (s.state == SC_RUN) { if (s.ret == LUA_NOREF) lua_pushboolean(L, 1); else lua_rawgeti(L, LUA_REGISTRYINDEX, s.ret); return 1; }
		if (s.state == SC_FAIL) return luaL_error(L, "client script '%s' failed to load: %s", n, s.err.c_str());
		return luaL_error(L, "client script '%s' is not loaded yet (the server must add it before '%s')", n, cur_name());
	}
	return luaL_error(L, "no client script named '%s' on this server", n);
}

// ---------------------------------------------------------------- draw (only inside nx.on("draw"))
static void need2d(lua_State *L) { if (!g_drawing2d) luaL_error(L, "draw.* can only be used inside nx.on(\"draw\", ...)"); }
static float N(lua_State *L, int i) { return (float)luaL_checknumber(L, i); }
static int d_rect(lua_State *L) { need2d(L); float c[4]; get_color(L, 5, c, WHITE); be_rect(N(L, 1), N(L, 2), N(L, 3), N(L, 4), c); return 0; }
static int d_outline(lua_State *L) {
	need2d(L); float x = N(L, 1), y = N(L, 2), w = N(L, 3), h = N(L, 4), c[4]; get_color(L, 5, c, WHITE); float t = (float)luaL_optnumber(L, 6, 1); if (t < 1) t = 1;
	be_rect(x, y, w, t, c); be_rect(x, y + h - t, w, t, c); be_rect(x, y + t, t, h - 2 * t, c); be_rect(x + w - t, y + t, t, h - 2 * t, c); return 0;
}
static int d_gradient(lua_State *L) {
	need2d(L); float x = N(L, 1), y = N(L, 2), w = N(L, 3), h = N(L, 4), a[4], b[4]; get_color(L, 5, a, WHITE); get_color(L, 6, b, a); bool horiz = lua_toboolean(L, 7) != 0;
	if (!g_gl) { float m[4]; for (int i = 0; i < 4; i++) m[i] = (a[i] + b[i]) / 2; be_rect(x, y, w, h, m); return 0; }
	if (horiz) nxr::rect4(x, y, w, h, a, b, b, a); else nxr::rect4(x, y, w, h, a, a, b, b); return 0;
}
static int d_line(lua_State *L) { need2d(L); float c[4]; get_color(L, 5, c, WHITE); if (g_gl) nxr::line(N(L, 1), N(L, 2), N(L, 3), N(L, 4), (float)luaL_optnumber(L, 6, 1), c); return 0; }
static void ring(float x, float y, float r, int seg, float a0, float a1, std::vector<float> &out) { for (int i = 0; i <= seg; i++) { float a = a0 + (a1 - a0) * i / seg; out.push_back(x + r * cosf(a)); out.push_back(y + r * sinf(a)); } }
static int d_circle(lua_State *L) {                                  // draw.circle(x, y, r, colour [, {fill=true, width=1, segments=32, from=deg, to=deg}])
	need2d(L); float x = N(L, 1), y = N(L, 2), r = N(L, 3), c[4]; get_color(L, 4, c, WHITE); if (!g_gl || r <= 0) return 0;
	int seg = (int)opt_field(L, 5, "segments", r < 8 ? 12 : r < 40 ? 24 : 48); if (seg < 3) seg = 3; if (seg > 256) seg = 256;
	float a0 = (float)(opt_field(L, 5, "from", 0) * 0.0174533), a1 = (float)(opt_field(L, 5, "to", 360) * 0.0174533); bool fill = opt_bool(L, 5, "fill", true); float wd = (float)opt_field(L, 5, "width", 1);
	std::vector<float> p; ring(x, y, r, seg, a0, a1, p);
	if (fill) { std::vector<float> f; f.push_back(x); f.push_back(y); f.insert(f.end(), p.begin(), p.end()); nxr::poly(f.data(), (int)f.size() / 2, c); }
	else for (size_t i = 0; i + 3 < p.size(); i += 2) nxr::line(p[i], p[i + 1], p[i + 2], p[i + 3], wd, c);
	return 0;
}
static int d_rounded(lua_State *L) {                                 // draw.rounded(x, y, w, h, radius, colour)
	need2d(L); float x = N(L, 1), y = N(L, 2), w = N(L, 3), h = N(L, 4), r = N(L, 5), c[4]; get_color(L, 6, c, WHITE);
	if (r > w / 2) r = w / 2; if (r > h / 2) r = h / 2; if (!g_gl || r < 1) { be_rect(x, y, w, h, c); return 0; }
	std::vector<float> p; int seg = r < 6 ? 4 : 8; const float PI = 3.14159265f;
	ring(x + w - r, y + r, r, seg, -PI / 2, 0, p); ring(x + w - r, y + h - r, r, seg, 0, PI / 2, p); ring(x + r, y + h - r, r, seg, PI / 2, PI, p); ring(x + r, y + r, r, seg, PI, PI * 1.5f, p);
	nxr::poly(p.data(), (int)p.size() / 2, c); return 0;
}
static int d_poly(lua_State *L) {                                    // draw.poly({x1, y1, x2, y2, ...}, colour)  convex
	need2d(L); luaL_checktype(L, 1, LUA_TTABLE); float c[4]; get_color(L, 2, c, WHITE); if (!g_gl) return 0;
	lua_Integer n = luaL_len(L, 1); if (n < 6 || n > 1024) return luaL_argerror(L, 1, "3..512 points expected");
	std::vector<float> p((size_t)n); for (lua_Integer i = 0; i < n; i++) { lua_rawgeti(L, 1, i + 1); p[(size_t)i] = (float)lua_tonumber(L, -1); lua_pop(L, 1); }
	nxr::poly(p.data(), (int)n / 2, c); return 0;
}
static int d_triangles(lua_State *L) {                               // draw.triangles({x,y, x,y, x,y, ...}, {colour per vertex} | colour)
	need2d(L); luaL_checktype(L, 1, LUA_TTABLE); if (!g_gl) return 0; lua_Integer n = luaL_len(L, 1) / 2; if (n < 3 || n > 3000) return luaL_argerror(L, 1, "3..3000 vertices");
	std::vector<float> xy((size_t)n * 2), col((size_t)n * 4); float one[4]; bool per = false;
	if (lua_type(L, 2) == LUA_TTABLE) { lua_rawgeti(L, 2, 1); per = lua_type(L, -1) == LUA_TTABLE || lua_type(L, -1) == LUA_TSTRING; lua_pop(L, 1); }
	if (!per) get_color(L, 2, one, WHITE);
	for (lua_Integer i = 0; i < n; i++) {
		lua_rawgeti(L, 1, i * 2 + 1); xy[(size_t)i * 2] = (float)lua_tonumber(L, -1); lua_rawgeti(L, 1, i * 2 + 2); xy[(size_t)i * 2 + 1] = (float)lua_tonumber(L, -1); lua_pop(L, 2);
		if (per) { lua_rawgeti(L, 2, i + 1); get_color(L, lua_gettop(L), &col[(size_t)i * 4], WHITE); lua_pop(L, 1); } else memcpy(&col[(size_t)i * 4], one, sizeof one);
	}
	nxr::tris(xy.data(), col.data(), (int)n); return 0;
}
static float text_px(lua_State *L, int idx) { return (float)opt_field(L, idx, "size", 16 * g_unit); }
static int d_text(lua_State *L) {                                    // draw.text(x, y, text [, {size, color, align, valign, shadow, outline, markup, wrap}]) -> w, h
	need2d(L); float x = N(L, 1), y = N(L, 2); size_t n; const char *s = luaL_checklstring(L, 3, &n); if (n > 4096) n = 4096;
	float px = text_px(L, 4); if (px < 4) px = 4; if (px > 256) px = 256; float c[4] = {1, 1, 1, 1};
	if (lua_type(L, 4) == LUA_TTABLE) { lua_getfield(L, 4, "color"); get_color(L, lua_gettop(L), c, WHITE); lua_pop(L, 1); }
	std::string al = opt_str(L, 4, "align", "left"), va = opt_str(L, 4, "valign", "top"); bool mk = opt_bool(L, 4, "markup", false), sh = opt_bool(L, 4, "shadow", false), ol = opt_bool(L, 4, "outline", false);
	float wrap = (float)opt_field(L, 4, "wrap", 0);
	std::vector<std::pair<size_t, size_t>> lines; size_t pos = 0;
	while (pos <= n && lines.size() < 128) {
		size_t nl = pos; while (nl < n && s[nl] != '\n') nl++;
		if (wrap > 0 && mk_width(s + pos, nl - pos, px, mk) > wrap) {
			size_t ls = pos, last = pos, i = pos;
			while (i < nl) { size_t we = i; while (we < nl && s[we] != ' ') we++;
				if (mk_width(s + ls, we - ls, px, mk) > wrap && last > ls) { lines.emplace_back(ls, last - ls); ls = last; while (ls < nl && s[ls] == ' ') ls++; i = ls; last = ls; continue; }
				last = we; i = we < nl ? we + 1 : nl; }
			lines.emplace_back(ls, nl - ls);
		} else lines.emplace_back(pos, nl - pos);
		pos = nl + 1;
	}
	float lh = be_lh(px), tw = 0; std::vector<float> lw; for (auto &l : lines) { float w = mk_width(s + l.first, l.second, px, mk); lw.push_back(w); if (w > tw) tw = w; }
	float th = lh * lines.size(), top = va == "middle" ? y - th / 2 : va == "bottom" ? y - th : y;
	const float black[4] = {0, 0, 0, c[3] * 0.85f}; float o = px / 14.0f; if (o < 1) o = 1;
	for (int pass = 0; pass < 3; pass++) {
		if ((pass == 0 && !ol) || (pass == 1 && !sh)) continue; int cur = -1;
		for (size_t i = 0; i < lines.size(); i++) {
			float lx = al == "center" ? x - lw[i] / 2 : al == "right" ? x - lw[i] : x, ly = top + lh * i; const char *ls = s + lines[i].first; size_t ln = lines[i].second; int cc = cur;
			if (pass == 0) { static const float D[8][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}, {-.7f, -.7f}, {.7f, -.7f}, {-.7f, .7f}, {.7f, .7f}}; for (auto &d : D) { cc = cur; mk_draw(lx + d[0] * o, ly + d[1] * o, ls, ln, px, c, mk, cc, black); } }
			else if (pass == 1) mk_draw(lx + o, ly + o, ls, ln, px, c, mk, cc, black);
			else mk_draw(lx, ly, ls, ln, px, c, mk, cc, nullptr);
			cur = cc;
		}
	}
	lua_pushnumber(L, tw); lua_pushnumber(L, th); return 2;
}
static int d_text_size(lua_State *L) {                               // draw.text_size(text [, size [, markup]]) -> w, h   (works everywhere)
	size_t n; const char *s = luaL_checklstring(L, 1, &n); float px = (float)luaL_optnumber(L, 2, 16 * g_unit); if (px < 4) px = 4; bool mk = lua_toboolean(L, 3) != 0;
	float w = 0, lines = 1; size_t st = 0; for (size_t i = 0; i <= n; i++) if (i == n || s[i] == '\n') { float lw = mk_width(s + st, i - st, px, mk); if (lw > w) w = lw; if (i < n) lines++; st = i + 1; }
	lua_pushnumber(L, w); lua_pushnumber(L, be_lh(px) * lines); return 2;
}
static int load_image(const char *p) {
	if (!safe_name(p) || !nxr::available()) return -1;
	return nxr::image(p, [](const char *pp, std::string &out) { int len = 0; byte *d = g_eng.COM_LoadFile ? g_eng.COM_LoadFile((char *)pp, 5, &len) : nullptr; if (!d) return false; out.assign((const char *)d, (size_t)(len > 0 ? len : 0)); g_eng.COM_FreeFile(d); return len > 0; });
}
static int d_image(lua_State *L) {       // draw.image(path, x, y [, w, h [, {color, angle, u0, v0, u1, v1, additive}]])
	need2d(L); const char *p = luaL_checkstring(L, 1); float x = N(L, 2), y = N(L, 3); if (!g_gl) return 0;
	int img = load_image(p); int iw, ih; if (!nxr::image_size(img, &iw, &ih)) return 0;
	float w = (float)luaL_optnumber(L, 4, iw), h = (float)luaL_optnumber(L, 5, ih); float c[4] = {1, 1, 1, 1};
	if (lua_type(L, 6) == LUA_TTABLE) { lua_getfield(L, 6, "color"); get_color(L, lua_gettop(L), c, WHITE); lua_pop(L, 1); }
	float uv[4] = {(float)opt_field(L, 6, "u0", 0), (float)opt_field(L, 6, "v0", 0), (float)opt_field(L, 6, "u1", 1), (float)opt_field(L, 6, "v1", 1)};
	float ang = (float)(opt_field(L, 6, "angle", 0) * 0.0174533), cx = x + w / 2, cy = y + h / 2, ca = cosf(ang), sa = sinf(ang), q[8];
	const float cr[4][2] = {{-w / 2, -h / 2}, {w / 2, -h / 2}, {w / 2, h / 2}, {-w / 2, h / 2}};
	for (int i = 0; i < 4; i++) { q[i * 2] = cx + cr[i][0] * ca - cr[i][1] * sa; q[i * 2 + 1] = cy + cr[i][0] * sa + cr[i][1] * ca; }
	nxr::image_quad(img, q, uv, c, opt_bool(L, 6, "additive", false)); return 0;
}
static int d_image_size(lua_State *L) { int img = load_image(luaL_checkstring(L, 1)); int w, h; if (!nxr::image_size(img, &w, &h)) return 0; lua_pushinteger(L, w); lua_pushinteger(L, h); return 2; }
static int d_clip(lua_State *L) { need2d(L); if (g_gl) nxr::scissor(true, (int)N(L, 1), (int)N(L, 2), (int)N(L, 3), (int)N(L, 4), g_h); return 0; }
static int d_unclip(lua_State *L) { need2d(L); if (g_gl) nxr::scissor(false, 0, 0, 0, 0, g_h); return 0; }

// ---------------------------------------------------------------- draw3d (only inside nx.on("draw3d"))
static void need3d(lua_State *L) { if (!g_drawing3d) luaL_error(L, "draw3d.* can only be used inside nx.on(\"draw3d\", ...)"); }
static int d3_line(lua_State *L) { need3d(L); float a[3], b[3], c[4]; get_vec(L, 1, a); get_vec(L, 2, b); get_color(L, 3, c, WHITE); float p[6] = {a[0], a[1], a[2], b[0], b[1], b[2]};
	nxr::segs3d(p, 1, c, (float)luaL_optnumber(L, 4, 2), lua_toboolean(L, 5) != 0, false); return 0; }
static int d3_box(lua_State *L) {                                    // draw3d.box(mins, maxs, colour [, {fill, xray, width}])
	need3d(L); float a[3], b[3], c[4]; get_vec(L, 1, a); get_vec(L, 2, b); get_color(L, 3, c, WHITE); bool xr = opt_bool(L, 4, "xray", false), fill = opt_bool(L, 4, "fill", false); float wd = (float)opt_field(L, 4, "width", 2);
	float v[8][3] = {{a[0], a[1], a[2]}, {b[0], a[1], a[2]}, {b[0], b[1], a[2]}, {a[0], b[1], a[2]}, {a[0], a[1], b[2]}, {b[0], a[1], b[2]}, {b[0], b[1], b[2]}, {a[0], b[1], b[2]}};
	static const int E[12][2] = {{0, 1}, {1, 2}, {2, 3}, {3, 0}, {4, 5}, {5, 6}, {6, 7}, {7, 4}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};
	float p[72]; for (int i = 0; i < 12; i++) for (int k = 0; k < 2; k++) for (int j = 0; j < 3; j++) p[i * 6 + k * 3 + j] = v[E[i][k]][j];
	if (fill) { float fc[4] = {c[0], c[1], c[2], c[3] * 0.35f}; static const int F[6][4] = {{0, 1, 2, 3}, {4, 5, 6, 7}, {0, 1, 5, 4}, {1, 2, 6, 5}, {2, 3, 7, 6}, {3, 0, 4, 7}};
		for (auto &f : F) { float q[12]; for (int k = 0; k < 4; k++) for (int j = 0; j < 3; j++) q[k * 3 + j] = v[f[k]][j]; nxr::fan3d(q, 4, fc, xr, false); } }
	nxr::segs3d(p, 12, c, wd, xr, false); return 0;
}
static int d3_circle(lua_State *L) {                                 // draw3d.circle(center, radius, colour [, {fill, xray, width, segments}])
	need3d(L); float o[3], c[4]; get_vec(L, 1, o); float r = N(L, 2); get_color(L, 3, c, WHITE); int seg = (int)opt_field(L, 4, "segments", 32); if (seg < 6) seg = 6; if (seg > 128) seg = 128;
	std::vector<float> p; for (int i = 0; i < seg; i++) { float a = 6.2831853f * i / seg; p.push_back(o[0] + r * cosf(a)); p.push_back(o[1] + r * sinf(a)); p.push_back(o[2]); }
	bool xr = opt_bool(L, 4, "xray", false); if (opt_bool(L, 4, "fill", false)) { float fc[4] = {c[0], c[1], c[2], c[3] * 0.35f}; nxr::fan3d(p.data(), seg, fc, xr, false); }
	nxr::lines3d(p.data(), seg, true, c, (float)opt_field(L, 4, "width", 2), xr, false); return 0;
}
static int d3_poly(lua_State *L) {                                   // draw3d.poly({{x,y,z}, ...}, colour [, {xray, additive}])  convex, filled
	need3d(L); luaL_checktype(L, 1, LUA_TTABLE); float c[4]; get_color(L, 2, c, WHITE); lua_Integer n = luaL_len(L, 1); if (n < 3 || n > 256) return luaL_argerror(L, 1, "3..256 points");
	std::vector<float> p((size_t)n * 3); for (lua_Integer i = 0; i < n; i++) { lua_rawgeti(L, 1, i + 1); get_vec(L, lua_gettop(L), &p[(size_t)i * 3]); lua_pop(L, 1); }
	nxr::fan3d(p.data(), (int)n, c, opt_bool(L, 3, "xray", false), opt_bool(L, 3, "additive", false)); return 0;
}

// ---------------------------------------------------------------- view, entities
static int v_origin(lua_State *L) { float o[3]; eye(o); lua_pushnumber(L, o[0]); lua_pushnumber(L, o[1]); lua_pushnumber(L, o[2]); return 3; }
static int v_angles(lua_State *L) { lua_pushnumber(L, g_view_ang[0]); lua_pushnumber(L, g_view_ang[1]); lua_pushnumber(L, g_view_ang[2]); return 3; }
static int v_fov(lua_State *L) { lua_pushnumber(L, g_fov); return 1; }
static int v_w2s(lua_State *L) { float w[3] = {N(L, 1), N(L, 2), N(L, 3)}, x, y; if (!world_to_screen(w, &x, &y)) return 0; lua_pushnumber(L, x); lua_pushnumber(L, y); return 2; }
static int v_forward(lua_State *L) { float f[3], r[3], u[3]; angle_vectors(g_view_ang, f, r, u); for (float v : f) lua_pushnumber(L, v); return 3; }
static int v_zoom(lua_State *L) { float fov = (float)luaL_checknumber(L, 1), t = (float)luaL_optnumber(L, 2, 0.25); double now = nxp::now();
	FX.fov_from = FX.fov_on ? FX.fov_cur : 0; FX.fov_to = fov < 0 ? 0 : fov > 170 ? 170 : fov; FX.fov_t0 = now; FX.fov_dur = t; FX.fov_release = fov <= 0; FX.fov_on = true; return 0; }
static int v_shake(lua_State *L) { FX.shake_amp = clampf((float)luaL_optnumber(L, 1, 2), 0, 30); FX.shake_freq = (float)luaL_optnumber(L, 2, 12); FX.shake_dur = (float)luaL_optnumber(L, 3, 0.8); FX.shake_t0 = nxp::now(); return 0; }
static int v_punch(lua_State *L) { double now = nxp::now(); float k = expf(-(float)(now - FX.punch_t0) * 6.0f); FX.punch[0] = clampf(FX.punch[0] * k + N(L, 1), -45, 45); FX.punch[1] = clampf(FX.punch[1] * k + (float)luaL_optnumber(L, 2, 0), -45, 45); FX.punch_t0 = now; return 0; }
static int v_sway(lua_State *L) { FX.sway_amp = clampf((float)luaL_checknumber(L, 1), 0, 30); FX.sway_speed = (float)luaL_optnumber(L, 2, 1); return 0; }
static int v_camera(lua_State *L) {                                  // view.camera({mode="third"|"fixed", dist, height, side, pos, angles, time, collide}) / view.camera() = normal
	double now = nxp::now(); float cur = S.cam_dur > 0 ? clampf((float)((now - S.cam_t0) / S.cam_dur), 0, 1) : 1; cur = S.cam_from + (S.cam_to - S.cam_from) * cur;
	std::string mode = opt_str(L, 1, "mode", "off");
	if (mode == "third") { S.cam_mode = 1; S.cam[0] = (float)opt_field(L, 1, "dist", 120); S.cam[1] = (float)opt_field(L, 1, "height", 0); S.cam[2] = (float)opt_field(L, 1, "side", 0); S.cam_to = 1; }
	else if (mode == "fixed") { lua_getfield(L, 1, "pos"); if (!lua_istable(L, -1)) return luaL_error(L, "fixed camera needs pos = {x, y, z}"); float p[3]; get_vec(L, lua_gettop(L), p); lua_pop(L, 1);
		float a[3] = {0, 0, 0}; lua_getfield(L, 1, "angles"); if (lua_istable(L, -1)) get_vec(L, lua_gettop(L), a); lua_pop(L, 1);
		S.cam_mode = 2; for (int i = 0; i < 3; i++) { S.cam[i] = p[i]; S.cam[3 + i] = a[i]; } S.cam_to = 1; }
	else S.cam_to = 0;
	S.cam_collide = opt_bool(L, 1, "collide", true); S.cam_from = cur; S.cam_t0 = now; S.cam_dur = (float)opt_field(L, 1, "time", 0.4); return 0;
}
static cl_entity_t *ent_at(int i) { return g_eng.GetEntityByIndex ? g_eng.GetEntityByIndex(i) : nullptr; }
static bool ent_fresh(cl_entity_t *e) { cl_entity_t *lp = g_eng.GetLocalPlayer ? g_eng.GetLocalPlayer() : nullptr; return e && lp && e->model && (e == lp || e->curstate.messagenum >= lp->curstate.messagenum); }
static int maxcl() { return g_eng.GetMaxClients ? g_eng.GetMaxClients() : 32; }
static int e_local(lua_State *L) { cl_entity_t *lp = g_eng.GetLocalPlayer ? g_eng.GetLocalPlayer() : nullptr; lua_pushinteger(L, lp ? lp->index : 0); return 1; }
static int e_origin(lua_State *L) { cl_entity_t *e = ent_at((int)luaL_checkinteger(L, 1)); if (!ent_fresh(e)) return 0; for (int i = 0; i < 3; i++) lua_pushnumber(L, e->origin[i]); return 3; }
static int e_get(lua_State *L) {                                     // ent.get(i) -> {index, origin, angles, model, player, sequence, frame, solid, rendermode} | nil (not in the last update)
	int i = (int)luaL_checkinteger(L, 1); cl_entity_t *e = ent_at(i); if (!ent_fresh(e)) return 0;
	lua_createtable(L, 0, 10); lua_pushinteger(L, i); lua_setfield(L, -2, "index");
	lua_createtable(L, 3, 0); for (int k = 0; k < 3; k++) { lua_pushnumber(L, e->origin[k]); lua_rawseti(L, -2, k + 1); } lua_setfield(L, -2, "origin");
	lua_createtable(L, 3, 0); for (int k = 0; k < 3; k++) { lua_pushnumber(L, e->angles[k]); lua_rawseti(L, -2, k + 1); } lua_setfield(L, -2, "angles");
	{ const char *mn = e->model ? (const char *)e->model : nullptr; char nb[65]; nb[0] = 0; if (mn) { memcpy(nb, mn, 64); nb[64] = 0; } lua_pushstring(L, nb); lua_setfield(L, -2, "model"); }   // model_s starts with char name[64]
	lua_pushboolean(L, i >= 1 && i <= maxcl()); lua_setfield(L, -2, "player");
	lua_pushinteger(L, e->curstate.sequence); lua_setfield(L, -2, "sequence"); lua_pushnumber(L, e->curstate.frame); lua_setfield(L, -2, "frame");
	lua_pushinteger(L, e->curstate.solid); lua_setfield(L, -2, "solid"); lua_pushinteger(L, e->curstate.effects); lua_setfield(L, -2, "effects");
	return 1;
}
static int e_players(lua_State *L) {                                 // ent.players() -> {{index, name, me, spectator, ping, origin|nil}, ...}   players this client knows
	lua_newtable(L); int n = 0; cl_entity_t *lp = g_eng.GetLocalPlayer ? g_eng.GetLocalPlayer() : nullptr;
	for (int i = 1; i <= maxcl() && i <= 64; i++) {
		hud_player_info_t pi; memset(&pi, 0, sizeof pi); if (g_eng.pfnGetPlayerInfo) g_eng.pfnGetPlayerInfo(i, &pi); if (!pi.name || !pi.name[0]) continue;
		lua_createtable(L, 0, 6); lua_pushinteger(L, i); lua_setfield(L, -2, "index"); lua_pushstring(L, pi.name); lua_setfield(L, -2, "name");
		lua_pushboolean(L, pi.thisplayer || (lp && lp->index == i)); lua_setfield(L, -2, "me"); lua_pushboolean(L, pi.spectator); lua_setfield(L, -2, "spectator"); lua_pushinteger(L, pi.ping); lua_setfield(L, -2, "ping");
		cl_entity_t *e = ent_at(i); if (ent_fresh(e)) { lua_createtable(L, 3, 0); for (int k = 0; k < 3; k++) { lua_pushnumber(L, e->origin[k]); lua_rawseti(L, -2, k + 1); } lua_setfield(L, -2, "origin"); }
		lua_rawseti(L, -2, ++n);
	}
	return 1;
}
static int e_render(lua_State *L) {                                  // ent.render(i, {hide, rendermode, renderamt, color, renderfx, scale}) / ent.render(i) = normal   (this client only)
	int i = (int)luaL_checkinteger(L, 1); if (i < 1 || i > 4095) return luaL_argerror(L, 1, "entity index");
	if (lua_isnoneornil(L, 2)) { FX.ent.erase(i); return 0; }
	EntOv o; o.flags = opt_bool(L, 2, "hide", false) ? 1 : 2; o.mode = (int)opt_field(L, 2, "rendermode", 0) & 7; o.amt = (int)clampf((float)opt_field(L, 2, "renderamt", 255), 0, 255);
	o.fx = (int)clampf((float)opt_field(L, 2, "renderfx", 0), 0, 30); o.scale = (float)opt_field(L, 2, "scale", 0); float c[4] = {1, 1, 1, 1}; lua_getfield(L, 2, "color"); get_color(L, lua_gettop(L), c, WHITE); lua_pop(L, 1);
	for (int k = 0; k < 3; k++) o.col[k] = (unsigned char)(c[k] * 255); if (FX.ent.size() < 512 || FX.ent.count(i)) FX.ent[i] = o; return 0;
}

// ---------------------------------------------------------------- input, sound, fx
static int keynum_of(lua_State *L, int idx) {
	if (lua_type(L, idx) == LUA_TNUMBER) return (int)lua_tointeger(L, idx) & 255;
	const char *s = luaL_checkstring(L, idx); if (s[0] && !s[1]) return (unsigned char)tolower((unsigned char)s[0]);
	static const struct { const char *n; int k; } K[] = {{"tab", K_TAB}, {"enter", K_ENTER}, {"escape", K_ESCAPE}, {"space", K_SPACE}, {"backspace", K_BACKSPACE}, {"up", K_UPARROW}, {"down", K_DOWNARROW},
		{"left", K_LEFTARROW}, {"right", K_RIGHTARROW}, {"alt", K_ALT}, {"ctrl", K_CTRL}, {"shift", K_SHIFT}, {"ins", K_INS}, {"del", K_DEL}, {"pgdn", K_PGDN}, {"pgup", K_PGUP}, {"home", K_HOME}, {"end", K_END},
		{"mwheeldown", K_MWHEELDOWN}, {"mwheelup", K_MWHEELUP}, {"mouse1", K_MOUSE1}, {"mouse2", K_MOUSE2}, {"mouse3", K_MOUSE3}, {"mouse4", K_MOUSE4}, {"mouse5", K_MOUSE5}};
	std::string l = s; for (char &c : l) c = (char)tolower((unsigned char)c);
	for (auto &k : K) if (l == k.n) return k.k;
	if (l.size() >= 2 && l[0] == 'f' && atoi(l.c_str() + 1) >= 1 && atoi(l.c_str() + 1) <= 12) return K_F1 + atoi(l.c_str() + 1) - 1;
	return luaL_argerror(L, idx, "unknown key name");
}
static int i_keynum(lua_State *L) { lua_pushinteger(L, keynum_of(L, 1)); return 1; }
static int i_down(lua_State *L) { lua_pushboolean(L, g_down[keynum_of(L, 1)] != 0); return 1; }
static int i_cursor(lua_State *L) {
	bool on = lua_toboolean(L, 1) != 0;
	if (on && !g_cursor && !S.cursor) { S.cx = g_w * 0.5f; S.cy = g_h * 0.5f; S.lock[0] = S.lock[1] = S.lock[2] = 0; if (g_eng.GetViewAngles) g_eng.GetViewAngles(S.lock); }
	g_cursor = on; return 0;
}
static int i_mouse(lua_State *L) { lua_pushnumber(L, S.cx); lua_pushnumber(L, S.cy); lua_pushboolean(L, g_cursor || S.cursor); return 3; }
static int i_text(lua_State *L) { g_text = lua_toboolean(L, 1) != 0; return 0; }
static int mask_of(lua_State *L, int idx) {
	if (lua_type(L, idx) != LUA_TTABLE) return 0; int m = 0;
	static const struct { const char *n; int b; } B[] = {{"attack", NX_IN_ATTACK}, {"attack2", NX_IN_ATTACK2}, {"jump", NX_IN_JUMP}, {"duck", NX_IN_DUCK}, {"move", NX_IN_MOVE}, {"strafe", NX_IN_STRAFE}, {"use", NX_IN_USE}, {"reload", NX_IN_RELOAD}, {"walk", NX_IN_WALK}, {"look", NX_IN_LOOK}};
	lua_Integer n = luaL_len(L, idx); for (lua_Integer i = 1; i <= n && i <= 16; i++) { lua_rawgeti(L, idx, i); const char *s = lua_tostring(L, -1); for (auto &b : B) if (s && !strcmp(s, b.n)) m |= b.b; lua_pop(L, 1); }
	return m;
}
static int i_block(lua_State *L) { g_block = mask_of(L, 1); g_force = mask_of(L, 2) & (NX_IN_DUCK | NX_IN_WALK | NX_IN_JUMP | NX_IN_ATTACK | NX_IN_ATTACK2 | NX_IN_USE); return 0; }
static bool wav_ok(const char *n) { std::string s = n ? n : ""; return safe_name(s) && ends_with(s, ".wav"); }
static int s_play(lua_State *L) { const char *n = luaL_checkstring(L, 1); if (!wav_ok(n)) return luaL_argerror(L, 1, "a .wav path below sound/ ([a-zA-Z0-9_./-])");
	if (g_eng.pfnPlaySoundByName) g_eng.pfnPlaySoundByName((char *)n, clampf((float)luaL_optnumber(L, 2, 1), 0, 1)); return 0; }
static int s_play3d(lua_State *L) {                                  // sound.play3d(path, {x,y,z} | ent [, volume, attn, pitch])
	const char *n = luaL_checkstring(L, 1); if (!wav_ok(n)) return luaL_argerror(L, 1, "a .wav path below sound/"); if (!g_eng.pEventAPI || !g_eng.pEventAPI->EV_PlaySound) return 0;
	float pos[3] = {0, 0, 0}; int ent = 0; if (lua_type(L, 2) == LUA_TNUMBER) { ent = (int)lua_tointeger(L, 2); cl_entity_t *e = ent_at(ent); if (e) for (int i = 0; i < 3; i++) pos[i] = e->origin[i]; } else get_vec(L, 2, pos);
	g_eng.pEventAPI->EV_PlaySound(ent, pos, 0, n, clampf((float)luaL_optnumber(L, 3, 1), 0, 1), (float)luaL_optnumber(L, 4, 0.8), 0, (int)clampf((float)luaL_optnumber(L, 5, 100), 1, 255)); return 0;
}
static int s_music(lua_State *L) {
	if (!g_eng.pfnClientCmd) return 0; if (lua_isnoneornil(L, 1)) { g_eng.pfnClientCmd((char *)"mp3 stop\n"); return 0; }
	std::string f = luaL_checkstring(L, 1); if (!safe_name(f) || !ends_with(f, ".mp3")) return luaL_argerror(L, 1, "a .mp3 path ([a-zA-Z0-9_./-])");
	std::string c = std::string(lua_toboolean(L, 2) ? "mp3 loop " : "mp3 play ") + f + "\n"; g_eng.pfnClientCmd((char *)c.c_str()); return 0;
}
static int f_particles(lua_State *L) {                               // fx.particles(kind, {x,y,z} [, {to, color, size, count, life}])
	std::string k = luaL_checkstring(L, 1); float a[3], b[3] = {0, 0, 0}; get_vec(L, 2, a); efx_api_s *fx = g_eng.pEfxAPI; if (!fx) return 0;
	if (lua_type(L, 3) == LUA_TTABLE) { lua_getfield(L, 3, "to"); if (lua_istable(L, -1)) get_vec(L, lua_gettop(L), b); lua_pop(L, 1); }
	float c[4] = {1, 0.8f, 0.3f, 1}; if (lua_type(L, 3) == LUA_TTABLE) { lua_getfield(L, 3, "color"); get_color(L, lua_gettop(L), c, c); lua_pop(L, 1); }
	int size = (int)opt_field(L, 3, "size", 16), count = (int)clampf((float)opt_field(L, 3, "count", 64), 1, 512); float life = (float)opt_field(L, 3, "life", 1);
	if (k == "explosion" && fx->R_ParticleExplosion) fx->R_ParticleExplosion(a); else if (k == "sparks" && fx->R_SparkShower) fx->R_SparkShower(a);
	else if (k == "teleport" && fx->R_TeleportSplash) fx->R_TeleportSplash(a); else if (k == "lava" && fx->R_LavaSplash) fx->R_LavaSplash(a);
	else if (k == "blob" && fx->R_BlobExplosion) fx->R_BlobExplosion(a); else if (k == "burst" && fx->R_ParticleBurst) fx->R_ParticleBurst(a, size, (int)(c[0] * 255), life);
	else if (k == "implosion" && fx->R_Implosion) fx->R_Implosion(a, (float)size * 4, count, life);
	else if (k == "beam" && fx->R_ParticleLine) fx->R_ParticleLine(a, b, (unsigned char)(c[0] * 255), (unsigned char)(c[1] * 255), (unsigned char)(c[2] * 255), life);
	else if (k != "explosion" && k != "sparks" && k != "teleport" && k != "lava" && k != "blob" && k != "burst" && k != "implosion" && k != "beam") return luaL_argerror(L, 1, "explosion, sparks, teleport, lava, blob, burst, implosion or beam");
	return 0;
}
static int f_light(lua_State *L) {                                   // fx.light(id, {pos | ent, offset, radius, color, life}) / fx.light(id) removes   (ids 1..1000 per server)
	int id = (int)luaL_checkinteger(L, 1); if (id < 1 || id > 1000) return luaL_argerror(L, 1, "1..1000"); int key = 100000 + id;
	if (lua_isnoneornil(L, 2)) { FX.lights.erase(key); return 0; }
	Light li; li.ent = (int)opt_field(L, 2, "ent", 0); li.radius = clampf((float)opt_field(L, 2, "radius", 200), 1, 2000); li.life = (float)opt_field(L, 2, "life", 0); li.born = nxp::now();
	li.pos[0] = li.pos[1] = li.pos[2] = 0; lua_getfield(L, 2, li.ent ? "offset" : "pos"); if (lua_istable(L, -1)) get_vec(L, lua_gettop(L), li.pos); lua_pop(L, 1);
	float c[4] = {1, 0.86f, 0.63f, 1}; lua_getfield(L, 2, "color"); get_color(L, lua_gettop(L), c, c); lua_pop(L, 1); for (int i = 0; i < 3; i++) li.col[i] = (unsigned char)(c[i] * 255);
	if (FX.lights.size() < 64 || FX.lights.count(key)) FX.lights[key] = li; return 0;
}

// ---------------------------------------------------------------- storage: 64 KB of values per server, kept on this PC
static const size_t STORE_MAX = 64 * 1024;
static size_t store_size() { size_t n = 0; for (auto &kv : g_store) n += kv.first.size() + kv.second.size() + 4; return n; }
static void store_load() {
	if (g_store_loaded) return; g_store_loaded = true; g_store.clear();
	const char *gd = g_eng.pfnGetGameDirectory ? g_eng.pfnGetGameDirectory() : nullptr; std::string who = "local";
	if (g_eng.pNetAPI && g_eng.pNetAPI->Status) { net_status_t ns; memset(&ns, 0, sizeof ns); g_eng.pNetAPI->Status(&ns); char b[48]; snprintf(b, sizeof b, "%d.%d.%d.%d:%d", ns.remote_address.ip[0], ns.remote_address.ip[1], ns.remote_address.ip[2], ns.remote_address.ip[3], ns.remote_address.port); who = b; }
	if (!gd || !*gd || (cv_store && cv_store->value == 0)) return;
	char hb[16]; snprintf(hb, sizeof hb, "%08x", nxcodec::fnv1a(who.data(), who.size()));
	g_store_file = std::string(gd) + "/nexus/data/" + hb + ".nxs";
	FILE *f = fopen(g_store_file.c_str(), "rb"); if (!f) return;
	std::string d; char buf[4096]; size_t n; while ((n = fread(buf, 1, sizeof buf, f)) > 0 && d.size() < STORE_MAX * 2) d.append(buf, n); fclose(f);
	nxcodec::R r{(const unsigned char *)d.data(), (const unsigned char *)d.data() + d.size()};
	if (r.u32() != 0x3153584Eu) return;                                // "NXS1"
	unsigned cnt = r.u16();
	for (unsigned i = 0; i < cnt && r.ok; i++) { unsigned kl = r.u16(); const char *k; if (!r.bytes(kl, &k)) break; uint32_t vl = r.u32(); const char *v; if (vl > STORE_MAX || !r.bytes(vl, &v)) break; g_store[std::string(k, kl)] = std::string(v, vl); }
	if (store_size() > STORE_MAX) g_store.clear();
}
static void store_save() {
	if (!g_store_dirty || g_store_file.empty()) return; g_store_dirty = false;
	const char *gd = g_eng.pfnGetGameDirectory ? g_eng.pfnGetGameDirectory() : nullptr; if (!gd) return;
	nxp::make_dir(std::string(gd) + "/nexus"); nxp::make_dir(std::string(gd) + "/nexus/data");
	nxcodec::W w; w.u32(0x3153584Eu); w.u16((unsigned)g_store.size());
	for (auto &kv : g_store) { w.u16((unsigned)kv.first.size()); w.b += kv.first; w.u32((uint32_t)kv.second.size()); w.b += kv.second; }
	std::string tmp = g_store_file + ".tmp"; FILE *f = fopen(tmp.c_str(), "wb"); if (!f) return;
	bool okk = fwrite(w.b.data(), 1, w.b.size(), f) == w.b.size(); fclose(f);
	if (okk) { remove(g_store_file.c_str()); rename(tmp.c_str(), g_store_file.c_str()); } else remove(tmp.c_str());
}
static int st_get(lua_State *L) { store_load(); std::string k = luaL_checkstring(L, 1); auto it = g_store.find(k); if (it == g_store.end()) { lua_pushvalue(L, 2); return 1; }
	nxcodec::R r{(const unsigned char *)it->second.data(), (const unsigned char *)it->second.data() + it->second.size()}; if (!nxv_push(L, r, 0)) { lua_settop(L, 2); lua_pushvalue(L, 2); } return 1; }
static int st_set(lua_State *L) {
	store_load(); size_t kl; const char *k = luaL_checklstring(L, 1, &kl); if (kl == 0 || kl > 64) return luaL_argerror(L, 1, "key: 1..64 characters");
	std::string key(k, kl); if (lua_isnoneornil(L, 2)) { if (g_store.erase(key)) g_store_dirty = true; return 0; }
	nxcodec::W w; int items = 0; nxv_put(L, 2, w, 0, items); std::string old = g_store.count(key) ? g_store[key] : std::string(); bool had = g_store.count(key) != 0;
	g_store[key] = w.b; if (store_size() > STORE_MAX) { if (had) g_store[key] = old; else g_store.erase(key); return luaL_error(L, "storage is full (64 KB per server)"); }
	g_store_dirty = true; return 0;
}
static int st_keys(lua_State *L) { store_load(); lua_createtable(L, (int)g_store.size(), 0); int i = 0; for (auto &kv : g_store) { lua_pushlstring(L, kv.first.data(), kv.first.size()); lua_rawseti(L, -2, ++i); } return 1; }
static int st_size(lua_State *L) { store_load(); lua_pushinteger(L, (lua_Integer)store_size()); lua_pushinteger(L, (lua_Integer)STORE_MAX); return 2; }

// ---------------------------------------------------------------- sandbox base library
static int b_load(lua_State *L) {                                    // load(text [, chunkname [, mode ignored [, env]]])  text only; env defaults to the caller's
	size_t n; const char *s = luaL_checklstring(L, 1, &n); const char *cn = luaL_optstring(L, 2, "=(load)");
	if (n >= 1 && s[0] == 0x1b) { lua_pushnil(L); lua_pushstring(L, "binary chunks are not allowed"); return 2; }
	if (luaL_loadbufferx(L, s, n, cn, "t") != LUA_OK) { lua_pushnil(L); lua_insert(L, -2); return 2; }
	if (!lua_isnoneornil(L, 4)) lua_pushvalue(L, 4); else { Script *sc = by_slot(g_cur); if (sc && sc->env != LUA_NOREF) lua_rawgeti(L, LUA_REGISTRYINDEX, sc->env); else lua_pushnil(L); }
	if (!lua_isnil(L, -1)) { if (!lua_setupvalue(L, -2, 1)) lua_pop(L, 1); } else lua_pop(L, 1);
	return 1;
}
static int b_setmetatable(lua_State *L) {                            // no finalizers: a __gc would run Lua code outside the guarded calls
	luaL_checktype(L, 1, LUA_TTABLE); int t = lua_type(L, 2); luaL_argexpected(L, t == LUA_TNIL || t == LUA_TTABLE, 2, "nil or table");
	if (t == LUA_TTABLE) { lua_getfield(L, 2, "__gc"); bool gc = !lua_isnil(L, -1); lua_pop(L, 1); if (gc) return luaL_error(L, "__gc metamethods are not allowed in client scripts"); }
	if (luaL_getmetafield(L, 1, "__metatable") != LUA_TNIL) return luaL_error(L, "cannot change a protected metatable");
	lua_settop(L, 2); lua_setmetatable(L, 1); return 1;
}
static int b_collect(lua_State *L) {                                 // collectgarbage("count" | "step" | "collect")
	const char *o = luaL_optstring(L, 1, "collect");
	if (!strcmp(o, "count")) { lua_pushnumber(L, g_mem / 1024.0); return 1; }
	if (!strcmp(o, "step")) { lua_pushboolean(L, lua_gc(L, LUA_GCSTEP, 0)); return 1; }
	if (!strcmp(o, "collect")) { lua_gc(L, LUA_GCCOLLECT); lua_pushinteger(L, 0); return 1; }
	return luaL_argerror(L, 1, "\"count\", \"step\" or \"collect\"");
}
static void reg(lua_State *L, const char *table, const luaL_Reg *f) { lua_newtable(L); luaL_setfuncs(L, f, 0); lua_setfield(L, -2, table); }
static bool create_state() {
	g_mem = 0; g_mem_hit = false; double mb = cv_mem ? cv_mem->value : 48; if (mb < 8) mb = 8; if (mb > 256) mb = 256; g_mem_limit = (size_t)(mb * 1024 * 1024);
	Ls = lua_newstate(l_alloc, nullptr); if (!Ls) return false;
	lua_State *L = Ls; lua_atpanic(L, [](lua_State *l) -> int { conf("[nexus lua] fatal: %s\n", lua_tostring(l, -1)); return 0; });
	lua_sethook(L, l_hook, LUA_MASKCOUNT, 1000); lstrlib_nx_tick = match_tick;
	auto open = [](lua_State *l) -> int {
		luaL_requiref(l, "_G", luaopen_base, 1); lua_pop(l, 1); luaL_requiref(l, "string", luaopen_string, 1); lua_pop(l, 1); luaL_requiref(l, "table", luaopen_table, 1); lua_pop(l, 1);
		luaL_requiref(l, "math", luaopen_math, 1); lua_pop(l, 1); luaL_requiref(l, "utf8", luaopen_utf8, 1); lua_pop(l, 1); luaL_requiref(l, "coroutine", luaopen_coroutine, 1); lua_pop(l, 1);
		luaL_requiref(l, "os", luaopen_os, 1); lua_pop(l, 1);
		lua_pushglobaltable(l);
		for (const char *k : {"dofile", "loadfile", "require", "package", "debug", "io", "warn"}) { lua_pushnil(l); lua_setfield(l, -2, k); }
		lua_pushcfunction(l, b_load); lua_setfield(l, -2, "load"); lua_pushcfunction(l, b_setmetatable); lua_setfield(l, -2, "setmetatable");
		lua_pushcfunction(l, b_collect); lua_setfield(l, -2, "collectgarbage"); lua_pushcfunction(l, nx_print); lua_setfield(l, -2, "print");
		lua_getfield(l, -1, "string"); lua_pushnil(l); lua_setfield(l, -2, "dump"); lua_pop(l, 1);
		lua_getfield(l, -1, "os"); lua_newtable(l); for (const char *k : {"time", "clock", "date", "difftime"}) { lua_getfield(l, -2, k); lua_setfield(l, -2, k); } lua_setfield(l, -3, "os"); lua_pop(l, 1);
		lua_pushliteral(l, ""); if (lua_getmetatable(l, -1)) { lua_pushboolean(l, 0); lua_setfield(l, -2, "__metatable"); lua_pop(l, 1); } lua_pop(l, 1);   // the string metatable cannot be replaced
		static const luaL_Reg NX[] = {{"on", nx_on}, {"off", nx_off}, {"receive", nx_receive}, {"send", nx_send}, {"print", nx_print}, {"time", nx_time}, {"frametime", nx_frametime}, {"screen", nx_screen},
			{"gl", nx_gl}, {"mem", nx_mem}, {"script", nx_script}, {"timer", nx_timer}, {"every", nx_every}, {"cancel", nx_cancel}, {"require", nx_require}, {nullptr, nullptr}};
		static const luaL_Reg DRAW[] = {{"rect", d_rect}, {"outline", d_outline}, {"gradient", d_gradient}, {"line", d_line}, {"circle", d_circle}, {"rounded", d_rounded}, {"poly", d_poly},
			{"triangles", d_triangles}, {"text", d_text}, {"text_size", d_text_size}, {"image", d_image}, {"image_size", d_image_size}, {"clip", d_clip}, {"unclip", d_unclip}, {nullptr, nullptr}};
		static const luaL_Reg DRAW3D[] = {{"line", d3_line}, {"box", d3_box}, {"circle", d3_circle}, {"poly", d3_poly}, {nullptr, nullptr}};
		static const luaL_Reg VIEW[] = {{"origin", v_origin}, {"angles", v_angles}, {"fov", v_fov}, {"w2s", v_w2s}, {"forward", v_forward}, {"zoom", v_zoom}, {"shake", v_shake}, {"punch", v_punch}, {"sway", v_sway}, {"camera", v_camera}, {nullptr, nullptr}};
		static const luaL_Reg ENT[] = {{"local_index", e_local}, {"origin", e_origin}, {"get", e_get}, {"players", e_players}, {"render", e_render}, {nullptr, nullptr}};
		static const luaL_Reg INPUT[] = {{"keynum", i_keynum}, {"down", i_down}, {"cursor", i_cursor}, {"mouse", i_mouse}, {"text", i_text}, {"block", i_block}, {nullptr, nullptr}};
		static const luaL_Reg SOUND[] = {{"play", s_play}, {"play3d", s_play3d}, {"music", s_music}, {nullptr, nullptr}};
		static const luaL_Reg FXR[] = {{"particles", f_particles}, {"light", f_light}, {nullptr, nullptr}};
		static const luaL_Reg STORE[] = {{"get", st_get}, {"set", st_set}, {"keys", st_keys}, {"size", st_size}, {nullptr, nullptr}};
		reg(l, "nx", NX); reg(l, "draw", DRAW); reg(l, "draw3d", DRAW3D); reg(l, "view", VIEW); reg(l, "ent", ENT); reg(l, "input", INPUT); reg(l, "sound", SOUND); reg(l, "fx", FXR); reg(l, "storage", STORE);
		lua_getfield(l, -1, "nx"); lua_pushstring(l, NEXUS_VERSION); lua_setfield(l, -2, "version"); lua_pop(l, 1);
		lua_pop(l, 1); return 0;
	};
	lua_pushcfunction(L, open);
	if (lua_pcall(L, 0, 0, 0) != LUA_OK) { conf("[nexus lua] cannot start: %s\n", lua_tostring(L, -1)); lua_close(L); Ls = nullptr; return false; }
	return true;
}
// runs one downloaded script in its own environment (globals of the script; reads fall back to the shared library)
struct RunCtx { Script *s; };
static int run_body(lua_State *L) {
	Script *s = ((RunCtx *)lua_touserdata(L, 1))->s; lua_settop(L, 0);
	std::string cn = "=" + s->name;
	if (luaL_loadbufferx(L, s->buf.data(), s->buf.size(), cn.c_str(), "t") != LUA_OK) { s->err = lua_tostring(L, -1) ? lua_tostring(L, -1) : "load error"; lua_pop(L, 1); return 0; }
	lua_newtable(L); lua_newtable(L); lua_pushglobaltable(L); lua_setfield(L, -2, "__index"); lua_setmetatable(L, -2);       // env
	lua_pushvalue(L, -1); s->env = luaL_ref(L, LUA_REGISTRYINDEX); lua_setupvalue(L, -2, 1);
	s->state = SC_RUN;                                                  // handlers registered while it runs belong to it
	bool okk = pcall_fn(s->slot, 0, "start", nullptr, 300, &s->ret);
	if (!okk) { s->state = SC_FAIL; if (s->err.empty()) s->err = "error while starting"; unhook_script(s->slot); return 0; }
	s->err.clear();
	return 0;
}
static void deliver(const std::string &name, const std::string &data);
static void try_run() {
	if (!Ls) return;
	for (auto &s : g_sc) {
		if (s.state == SC_WAIT) return;                                    // keep the order the server gave
		if (s.state != SC_READY) continue;
		RunCtx ctx{&s}; s.err.clear(); s.errors = 0;
		lua_pushcfunction(Ls, run_body); lua_pushlightuserdata(Ls, &ctx);
		if (lua_pcall(Ls, 1, 0, 0) != LUA_OK) { s.err = lua_tostring(Ls, -1) ? lua_tostring(Ls, -1) : "?"; lua_pop(Ls, 1); s.state = SC_FAIL; }
		if (s.state == SC_RUN) { s.buf.clear(); s.buf.shrink_to_fit(); report(s, true, ""); }
		else { if (s.state != SC_FAIL) s.state = SC_FAIL; conf("[nexus lua] %s failed to start: %s\n", s.name.c_str(), s.err.c_str()); report(s, false, s.err); }
	}
	auto pend = std::move(g_pending); g_pending.clear(); g_pending_bytes = 0;
	for (auto &m : pend) deliver(m.first, m.second);
}

// ---------------------------------------------------------------- messages from the server
struct MsgCtx { const std::string *data; bool okk; };
static void push_msg(lua_State *L, void *ud) {
	MsgCtx *m = (MsgCtx *)ud; nxcodec::R r{(const unsigned char *)m->data->data(), (const unsigned char *)m->data->data() + m->data->size()};
	int top = lua_gettop(L); if (!nxv_push(L, r, 0) || r.p != r.e) { lua_settop(L, top); lua_pushnil(L); m->okk = false; }
}
static void deliver(const std::string &name, const std::string &data) {
	for (auto &s : g_sc) if (s.state == SC_WAIT || s.state == SC_READY) {    // not every script runs yet: keep it for them (64 KB at most)
		if (g_pending_bytes + data.size() < 65536 && g_pending.size() < 256) { g_pending.emplace_back(name, data); g_pending_bytes += data.size(); }
		return;
	}
	std::string ev = "net:" + name; MsgCtx m{&data, true}; dispatch(ev.c_str(), 1, push_msg, &m);
}

// ---------------------------------------------------------------- lifecycle
static void shutdown() {
	store_save();
	if (Ls) { g_deadline = nxp::real_now() + 0.05; lua_close(Ls); Ls = nullptr; }
	g_deadline = 0; g_sc.clear(); g_ev.clear(); g_timers.clear(); g_out.clear(); g_pending.clear(); g_pending_bytes = 0; g_in.clear(); g_in_open = false;
	g_cursor = g_text = g_shift = false; g_block = g_force = 0; memset(g_down, 0, sizeof g_down); g_store.clear(); g_store_loaded = false; g_store_file.clear(); g_store_dirty = false;
	for (auto it = FX.lights.begin(); it != FX.lights.end();) { if (it->first > 100000) it = FX.lights.erase(it); else ++it; }
}
static void unload(int slot) {
	if (!Ls) return;
	if (slot == 0) { shutdown(); return; }
	Script *s = by_slot(slot); if (!s) return;
	if (s->state == SC_RUN) { auto it = g_ev.find("unload"); if (it != g_ev.end()) { std::vector<Handler> hs = it->second; for (auto &h : hs) if (h.slot == slot) call_ref(h.ref, slot, "unload"); } }
	unhook_script(slot);
	if (s->env != LUA_NOREF) luaL_unref(Ls, LUA_REGISTRYINDEX, s->env); if (s->ret != LUA_NOREF) luaL_unref(Ls, LUA_REGISTRYINDEX, s->ret);
	for (size_t i = 0; i < g_sc.size(); i++) if (g_sc[i].slot == slot) { g_sc.erase(g_sc.begin() + (long)i); break; }
	try_run();
}
static void on_op(Rd &r) {                                            // NX_OP_LUA from the server
	int sub = r.u8(); if (!r.ok) return;
	if (sub == NX_LUA_KILL) { shutdown(); return; }
	if (!enabled()) { if (sub == NX_LUA_OFFER) { int slot = r.u16(); if (r.ok) out_cmd("nexus_lua err " + std::to_string(slot) + " " + hex("nexus_lua 0 (switched off by the player)")); } return; }
	if (sub == NX_LUA_OFFER) {
		int slot = r.u16(); uint32_t h = 0; for (int i = 0; i < 4; i++) h |= (uint32_t)r.u8() << (8 * i);
		uint32_t raw = 0, packed = 0; for (int i = 0; i < 4; i++) raw |= (uint32_t)r.u8() << (8 * i); for (int i = 0; i < 4; i++) packed |= (uint32_t)r.u8() << (8 * i);
		int fl = r.u8(); std::string name = r.str(); if (!r.ok) return;
		bool okname = !name.empty() && name.size() <= 47; for (char c : name) if (!(isalnum((unsigned char)c) || c == '_' || c == '-' || c == '.')) okname = false;
		size_t total = raw; for (auto &s : g_sc) total += s.raw;
		if (!okname || raw == 0 || raw > NEXUS_LUA_MAX_SCRIPT || packed == 0 || packed > raw + 64 || total > NEXUS_LUA_MAX_TOTAL || g_sc.size() >= NEXUS_LUA_MAX_SCRIPTS || by_slot(slot) || slot <= 0) return;
		if (!Ls && !create_state()) return;
		Script s; s.slot = slot; s.hash = h; s.raw = raw; s.packed = packed; s.lz = (fl & 1) != 0; s.name = name;
		char b[64]; auto it = g_cache.find(h);
		if (it != g_cache.end() && it->second.size() == raw) { s.buf = it->second; s.state = SC_READY; snprintf(b, sizeof b, "nexus_lua have %d %u", slot, h); }
		else { s.state = SC_WAIT; s.buf.reserve(packed); snprintf(b, sizeof b, "nexus_lua need %d %u", slot, h); }
		g_sc.push_back(s); out_cmd(b); try_run(); return;
	}
	if (sub == NX_LUA_CHUNK) {
		int slot = r.u16(); uint32_t off = 0; for (int i = 0; i < 4; i++) off |= (uint32_t)r.u8() << (8 * i); std::string d = r.str(); if (!r.ok) return;
		Script *s = by_slot(slot); if (!s || s->state != SC_WAIT || off != s->buf.size() || s->buf.size() + d.size() > s->packed) return;
		s->buf += d; if (s->buf.size() < s->packed) return;
		std::string src; bool okk = s->lz ? nxcodec::lz_unpack((const unsigned char *)s->buf.data(), s->buf.size(), s->raw, src) : (src = s->buf, src.size() == s->raw);
		if (!okk || nxcodec::fnv1a(src.data(), src.size()) != s->hash) { s->state = SC_FAIL; s->err = "download damaged (hash mismatch)"; report(*s, false, s->err); s->buf.clear(); try_run(); return; }
		if (g_cache_bytes + src.size() > (8u << 20)) { g_cache.clear(); g_cache_bytes = 0; }
		g_cache[s->hash] = src; g_cache_bytes += src.size(); s->buf.swap(src); s->state = SC_READY; try_run(); return;
	}
	if (sub == NX_LUA_UNLOAD) { int slot = r.u16(); if (r.ok) unload(slot); return; }
	if (sub == NX_LUA_MSG) {
		int fl = r.u8(); std::string name; if (fl & 1) name = r.str(); std::string d = r.str(); if (!r.ok) return;
		if (fl & 1) { g_in_name = name; g_in.clear(); g_in_open = true; }
		if (!g_in_open) return;
		if (g_in.size() + d.size() > NEXUS_LUA_MAX_MSG) { g_in_open = false; g_in.clear(); return; }
		g_in += d; if (!(fl & 2)) return;
		g_in_open = false; if (!Ls || !safe_name(g_in_name)) return;
		std::string data; data.swap(g_in); deliver(g_in_name, data); return;
	}
	r.ok = false;
}

// ---------------------------------------------------------------- engine-side entry points
static void push_num(lua_State *L, void *ud) { lua_pushnumber(L, *(double *)ud); }
static void frame() {
	double now = nxp::now(); g_frametime = g_last_frame > 0 ? now - g_last_frame : 0; if (g_frametime > 1) g_frametime = 1; g_last_frame = now;
	while (!g_out.empty() && server_cmd(g_out.front())) g_out.pop_front();
	if (!Ls) return;
	if (g_store_dirty && now - g_store_saved > 10) { g_store_saved = now; store_save(); }
	if (!g_timers.empty()) {
		std::vector<Timer> due; for (auto &t : g_timers) if (!t.dead && now >= t.at) due.push_back(t);
		for (auto &t : due) {
			for (auto &x : g_timers) if (x.id == t.id) { if (x.every > 0) x.at = now + x.every; else x.dead = true; }
			Script *s = by_slot(t.slot); if (!s || s->state != SC_RUN) continue;
			call_ref(t.ref, t.slot, "timer");
			if (t.every <= 0) luaL_unref(Ls, LUA_REGISTRYINDEX, t.ref);
		}
		for (size_t i = 0; i < g_timers.size();) { if (g_timers[i].dead) g_timers.erase(g_timers.begin() + (long)i); else i++; }
	}
	double dt = g_frametime; dispatch("frame", 1, push_num, &dt);
}
struct WH { int w, h; };
static void push_wh(lua_State *L, void *ud) { WH *w = (WH *)ud; lua_pushinteger(L, w->w); lua_pushinteger(L, w->h); }
static void draw2d() {
	if (!Ls) return;
	if (g_w != g_last_w || g_h != g_last_h) { g_last_w = g_w; g_last_h = g_h; WH w{g_w, g_h}; dispatch("resize", 2, push_wh, &w); }
	g_drawing2d = true; WH w{g_w, g_h}; dispatch("draw", 2, push_wh, &w); g_drawing2d = false;
	if (g_gl) nxr::scissor(false, 0, 0, 0, 0, g_h);
}
static bool wants3d() { if (!Ls) return false; auto it = g_ev.find("draw3d"); return it != g_ev.end() && !it->second.empty(); }
static void draw3d() { g_drawing3d = true; dispatch("draw3d", 0, nullptr, nullptr); g_drawing3d = false; }
struct KeyArg { int key, down; const char *binding; };
static void push_key(lua_State *L, void *ud) { KeyArg *k = (KeyArg *)ud; lua_pushinteger(L, k->key); lua_pushboolean(L, k->down); lua_pushstring(L, k->binding ? k->binding : ""); }
struct MouseArg { int btn, down; float x, y; };
static void push_mouse(lua_State *L, void *ud) { MouseArg *m = (MouseArg *)ud; lua_pushinteger(L, m->btn); lua_pushboolean(L, m->down); lua_pushnumber(L, m->x); lua_pushnumber(L, m->y); }
static void push_char(lua_State *L, void *ud) { lua_pushstring(L, (const char *)ud); }
static char shifted(int k) {
	if (k >= 'a' && k <= 'z') return (char)(k - 32);
	const char *a = "1234567890-=[]\\;',./`", *b = "!@#$%^&*()_+{}|:\"<>?~"; const char *p = strchr(a, k); return p ? b[p - a] : (char)k;
}
// 1 = the game gets the key, 0 = a script swallowed it
static int key(int down, int keynum, const char *binding) {
	if (keynum < 0 || keynum > 255) return 1;
	if (keynum == K_SHIFT) g_shift = down != 0;
	bool reserved = keynum == K_ESCAPE || keynum == '`' || keynum == '~';
	if (!Ls || (cv_keys && cv_keys->value == 0)) { g_down[keynum] = (unsigned char)(down ? 1 : 0); return 1; }
	bool was = g_down[keynum] != 0; g_down[keynum] = (unsigned char)(down ? 1 : 0);
	bool swallow = false;
	if ((g_cursor) && keynum >= K_MOUSE1 && keynum <= K_MOUSE1 + 2) { MouseArg m{keynum - K_MOUSE1 + 1, down, S.cx, S.cy}; dispatch("mouse", 4, push_mouse, &m); swallow = true; }
	if (g_text && down && keynum >= 32 && keynum < 127 && !reserved) { char ch[2] = {g_shift ? shifted(keynum) : (char)keynum, 0}; dispatch("char", 1, push_char, ch); swallow = true; }
	KeyArg k{keynum, down, binding}; if (dispatch("key", 3, push_key, &k)) swallow = true;
	if (g_text && !reserved && keynum != K_MOUSE1 && keynum != K_MOUSE1 + 1) swallow = true;
	(void)was; return (swallow && !reserved) ? 0 : 1;
}
static void cmd_list() {
	conf("Nexus client Lua: %s, %s, memory %.0f / %.0f KB, %d scripts\n", enabled() ? "on" : "OFF (nexus_lua 0)", Ls ? "running" : "not started", g_mem / 1024.0, g_mem_limit / 1024.0, (int)g_sc.size());
	static const char *const ST[] = {"downloading", "ready", "running", "FAILED", "gone"};
	for (auto &s : g_sc) conf("  %-24s %-11s %7zu bytes  cpu %.1f ms%s%s\n", s.name.c_str(), ST[s.state], s.raw, s.cpu * 1000, s.err.empty() ? "" : "  ", s.err.c_str());
}
static void cmd_stop() { if (Ls) conf("[nexus lua] stopped by the player\n"); for (auto &s : g_sc) { s.state = SC_FAIL; s.err = "stopped by the player (nexus_lua_stop)"; report(s, false, s.err); } while (!g_out.empty() && server_cmd(g_out.front())) g_out.pop_front(); shutdown(); }
static void init_cvars() {
	if (!g_eng.pfnRegisterVariable) return;
	cv_lua = g_eng.pfnRegisterVariable((char *)"nexus_lua", (char *)"1", FCVAR_ARCHIVE);               // 0 = never run scripts from servers
	cv_mem = g_eng.pfnRegisterVariable((char *)"nexus_lua_mem", (char *)"48", FCVAR_ARCHIVE);          // MB for all scripts of one server
	cv_ms = g_eng.pfnRegisterVariable((char *)"nexus_lua_ms", (char *)"10", FCVAR_ARCHIVE);            // max ms one script call may run
	cv_store = g_eng.pfnRegisterVariable((char *)"nexus_lua_storage", (char *)"1", FCVAR_ARCHIVE);     // 0 = scripts may not keep data on this PC
	if (g_eng.pfnAddCommand) { g_eng.pfnAddCommand((char *)"nexus_lua_list", cmd_list); g_eng.pfnAddCommand((char *)"nexus_lua_stop", cmd_stop); }
}
}   // namespace nxl
