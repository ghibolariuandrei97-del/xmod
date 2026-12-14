// main.cpp - Metamod entry points, hooks, cvars and shared helpers of xmod_physics.
#include "px.h"
#include <cstdarg>
#include <cstdio>
#include <set>
#include <thread>

enginefuncs_t g_engfuncs;
globalvars_t *gpGlobals;
meta_globals_t *gpMetaGlobals;
mutil_funcs_t *gpMetaUtilFuncs;
gamedll_funcs_t *gpGamedllFuncs;
plugin_info_t Plugin_info = {META_INTERFACE_VERSION, "xmod_physics", PX_VERSION, __DATE__, "Andrew & Claude", "", "XPHYSICS", PT_ANYTIME, PT_ANYTIME};

const XmodApi *g_xmod = nullptr;
XmodExt *g_xext = nullptr;
std::unordered_map<int, BodyX> g_bx;
Cv cv;

void px_log(const char *fmt, ...) {
	char b[1024]; va_list ap; va_start(ap, fmt); int n = snprintf(b, sizeof b, "[physics] "); vsnprintf(b + n, sizeof b - n, fmt, ap); va_end(ap);
	if (g_xmod) g_xmod->log(b);
}
void Args::err(const char *fmt, ...) const { char b[512]; va_list ap; va_start(ap, fmt); vsnprintf(b, sizeof b, fmt, ap); va_end(ap); g_xmod->call_error(c, b); }
XmodValue *px_vec(const float *x) { XmodValue *a = g_xmod->val_array(); for (int k = 0; k < 3; k++) g_xmod->val_push(a, g_xmod->val_num(x[k])); return a; }
XmodValue *px_vec3(float a, float b, float c) { float v[3] = {a, b, c}; return px_vec(v); }
void Args::ret_vec(const float *x) const { ret(px_vec(x)); }
bool Opt::vec_of(const XmodValue *x, float *o) {
	if (!x) return false;
	int t = g_xmod->val_type(x);
	if (t == XV_INT || t == XV_NUM) { o[0] = o[1] = o[2] = (float)g_xmod->val_get_num(x, 0); return true; }
	if (t == XV_ARRAY && g_xmod->val_len(x) >= 3) { for (int k = 0; k < 3; k++) o[k] = (float)g_xmod->val_get_num(g_xmod->val_at(x, k), 0); return true; }
	if (t == XV_MAP) {
		const XmodValue *a = g_xmod->val_get(x, "x"), *b = g_xmod->val_get(x, "y"), *c = g_xmod->val_get(x, "z");
		if (a && b && c) { o[0] = (float)g_xmod->val_get_num(a, 0); o[1] = (float)g_xmod->val_get_num(b, 0); o[2] = (float)g_xmod->val_get_num(c, 0); return true; }
		// Lua arrays with holes / mixed tables arrive as maps with "1","2","3" keys
		a = g_xmod->val_get(x, "1"); b = g_xmod->val_get(x, "2"); c = g_xmod->val_get(x, "3");
		if (a && b && c) { o[0] = (float)g_xmod->val_get_num(a, 0); o[1] = (float)g_xmod->val_get_num(b, 0); o[2] = (float)g_xmod->val_get_num(c, 0); return true; }
	}
	return false;
}

edict_t *px_edict(int i) {
	if (i <= 0 || !gpGlobals || i >= gpGlobals->maxEntities) return nullptr;
	edict_t *e = INDEXENT(i); if (!e || e->free) return nullptr;
	if (i > gpGlobals->maxClients && !e->pvPrivateData) return nullptr;
	return e;
}
int px_free_edicts() {
	int n = 0; for (int i = gpGlobals->maxClients + 1; i < gpGlobals->maxEntities; i++) { edict_t *e = INDEXENT(i); if (!e || e->free) n++; }
	return n;
}
bool px_is_player(int i) { return gpGlobals && i >= 1 && i <= gpGlobals->maxClients; }
void px_vec_angles(const float *a, float *f, float *r, float *u) {
	const float D = 0.017453292519943295f;
	float sp = sinf(a[0] * D), cp = cosf(a[0] * D), sy = sinf(a[1] * D), cy = cosf(a[1] * D), sr = sinf(a[2] * D), cr = cosf(a[2] * D);
	if (f) { f[0] = cp * cy; f[1] = cp * sy; f[2] = -sp; }
	if (r) { r[0] = -sr * sp * cy + cr * sy; r[1] = -sr * sp * sy - cr * cy; r[2] = -sr * cp; }
	if (u) { u[0] = cr * sp * cy + sr * sy; u[1] = cr * sp * sy - sr * cy; u[2] = cr * cp; }
}

// ---- precache bookkeeping: SET_MODEL with a model that was never precached kills the server, so we only allow known ones
static std::set<std::string> g_precached;
static std::string lower(const char *s) { std::string r = s ? s : ""; for (char &c : r) c = (char)tolower((unsigned char)c); return r; }
void px_note_precache(const char *m) { if (m && *m) g_precached.insert(lower(m)); }
bool px_precached(const char *m) { if (!m || !*m) return false; if (m[0] == '*') return true; return g_precached.count(lower(m)) != 0; }

BodyX *bx(int h) { auto it = g_bx.find(h); return it == g_bx.end() ? nullptr : &it->second; }
BodyX *bx_by_ent(int ent) { if (ent <= 0) return nullptr; for (auto &kv : g_bx) if (kv.second.ent == ent && kv.second.kind != BK_PLAYER) return &kv.second; return nullptr; }
int body_of_ent(int ent) { BodyX *b = bx_by_ent(ent); return b ? b->h : 0; }
void bx_remove(int h, bool remove_entity) {
	BodyX *b = bx(h);
	for (size_t i = 0; i < g_holds.size();) { if (g_holds[i].body == h) g_holds.erase(g_holds.begin() + i); else i++; }
	for (auto it = g_cars.begin(); it != g_cars.end();) {
		if (it->second.body == h) { if (it->second.driver) car_set_driver(it->second, 0); for (int we : it->second.wheel_ents) { edict_t *e = px_edict(we); if (e) REMOVE_ENTITY(e); } it = g_cars.erase(it); }
		else ++it;
	}
	if (b && remove_entity && b->own_ent && b->ent) { edict_t *e = px_edict(b->ent); if (e && e->serialnumber == b->serial) REMOVE_ENTITY(e); }
	g_bx.erase(h);
	pc::body_remove(h);
}

// ---------------------------------------------------------------------------------------------- hooks
static int eh_PrecacheModel(char *s) { px_note_precache(s); RETURN_META_VALUE(MRES_IGNORED, 0); }

// ---- bullets: every CS gun shot is a client event played by the game (PLAYBACK_EVENT_FULL with the shooter as invoker)
struct WForce { const char *w; float force, range; };
static const WForce k_wforce[] = {
	{"knife", 2500, 64}, {"glock18", 1400, 8192}, {"usp", 1600, 8192}, {"p228", 1600, 8192}, {"deagle", 3200, 8192}, {"fiveseven", 1500, 8192}, {"elite", 1500, 8192},
	{"mac10", 1300, 8192}, {"tmp", 1300, 8192}, {"mp5", 1400, 8192}, {"ump45", 1700, 8192}, {"p90", 1400, 8192},
	{"galil", 2600, 8192}, {"famas", 2600, 8192}, {"ak47", 3000, 8192}, {"m4a1", 2800, 8192}, {"sg552", 2800, 8192}, {"aug", 2800, 8192},
	{"scout", 4500, 8192}, {"awp", 9000, 8192}, {"g3sg1", 4500, 8192}, {"sg550", 4200, 8192}, {"m249", 3000, 8192},
	{"m3", 6500, 2048}, {"xm1014", 5500, 2048}, {nullptr, 2000, 8192}};
static void weapon_of(edict_t *e, char *out, size_t n) {
	out[0] = 0; if (!e->v.viewmodel) return;
	const char *vm = STRING(e->v.viewmodel); const char *b = strrchr(vm, '/'); b = b ? b + 1 : vm;
	if (!strncmp(b, "v_", 2)) b += 2;
	snprintf(out, n, "%s", b); char *dot = strrchr(out, '.'); if (dot) *dot = 0;
}
static void on_shot(edict_t *pl) {
	if (cvf(cv.bullets, 1) == 0 || !pc::ready()) return;
	int id = px_index(pl); if (!px_is_player(id) || pl->v.deadflag != DEAD_NO) return;
	char w[32]; weapon_of(pl, w, sizeof w);
	const WForce *wf = k_wforce; while (wf->w && strcmp(wf->w, w)) wf++;
	float eye[3], ang[3], f[3]; for (int k = 0; k < 3; k++) { eye[k] = pl->v.origin[k] + pl->v.view_ofs[k]; ang[k] = pl->v.v_angle[k] + pl->v.punchangle[k]; }
	px_vec_angles(ang, f, nullptr, nullptr);
	float end[3] = {eye[0] + f[0] * wf->range, eye[1] + f[1] * wf->range, eye[2] + f[2] * wf->range};
	pc::Hit hit; if (!pc::raycast(eye, end, 0, true, true, false, hit) || hit.body <= 0) return;
	BodyX *b = bx(hit.body); if (!b || b->kind == BK_BRUSH || b->kind == BK_PLAYER) return;
	// something else (a player, a hostage, a wall entity) in front of it stops the bullet
	TraceResult tr; TRACE_LINE(eye, end, 0, pl, &tr);
	if (tr.pHit && tr.flFraction < hit.fraction - 0.002f) { int he = px_index(tr.pHit); if (he != b->ent && (px_is_player(he) || !body_of_ent(he))) return; }
	float j = wf->force * cvf(cv.bullet_force, 1);
	float imp[3] = {f[0] * j, f[1] * j, f[2] * j};
	pc::body_impulse(hit.body, imp, hit.pos);
	XmodValue *a = g_xmod->val_array();
	g_xmod->val_push(a, g_xmod->val_int(id)); g_xmod->val_push(a, g_xmod->val_int(hit.body)); g_xmod->val_push(a, g_xmod->val_cstr(w));
	for (int k = 0; k < 3; k++) g_xmod->val_push(a, g_xmod->val_num(hit.pos[k]));
	for (int k = 0; k < 3; k++) g_xmod->val_push(a, g_xmod->val_num(f[k]));
	g_xmod->emit_event("physics:shot", a);
}
static void eh_PlaybackEvent(int flags, const edict_t *inv, unsigned short ev, float d, float *o, float *an, float f1, float f2, int i1, int i2, int b1, int b2) {
	(void)flags; (void)ev; (void)d; (void)o; (void)an; (void)f1; (void)f2; (void)i1; (void)i2; (void)b1; (void)b2;
	gpMetaGlobals->mres = MRES_IGNORED;
	if (inv && px_is_player(px_index(inv))) on_shot((edict_t *)inv);
}
// ---- explosions: the game draws every explosion with an SVC_TEMPENTITY TE_EXPLOSION message; we read its position
static int g_te_stage = -1, g_te_coords = 0; static float g_te_pos[3]; static float g_last_ex_t = -1, g_last_ex[3];
static void eh_MessageBegin(int dest, int type, const float *org, edict_t *ed) { (void)dest; (void)org; (void)ed; gpMetaGlobals->mres = MRES_IGNORED; g_te_stage = (type == SVC_TEMPENTITY) ? 0 : -1; g_te_coords = 0; }
static void eh_WriteByte(int v) { gpMetaGlobals->mres = MRES_IGNORED; if (g_te_stage == 0) g_te_stage = (v == TE_EXPLOSION) ? 1 : -1; }
static void eh_WriteCoord(float v) { gpMetaGlobals->mres = MRES_IGNORED; if (g_te_stage == 1 && g_te_coords < 3) g_te_pos[g_te_coords++] = v; }
static void eh_MessageEnd_Post() {
	gpMetaGlobals->mres = MRES_IGNORED;
	bool ex = g_te_stage == 1 && g_te_coords == 3; g_te_stage = -1;
	if (!ex || cvf(cv.explosions, 1) == 0 || !pc::ready()) return;
	float t = gpGlobals->time, dd = 0; for (int k = 0; k < 3; k++) dd += (g_te_pos[k] - g_last_ex[k]) * (g_te_pos[k] - g_last_ex[k]);
	if (g_last_ex_t >= 0 && t - g_last_ex_t < 0.3f && dd < 160 * 160) return;   // C4 draws several explosions at once
	g_last_ex_t = t; memcpy(g_last_ex, g_te_pos, sizeof g_te_pos);
	int n = px_explode(g_te_pos, cvf(cv.ex_radius, 350), cvf(cv.ex_force, 40000), 0.35f, true, true, 0);
	XmodValue *a = g_xmod->val_array();
	for (int k = 0; k < 3; k++) g_xmod->val_push(a, g_xmod->val_num(g_te_pos[k]));
	g_xmod->val_push(a, g_xmod->val_int(n));
	g_xmod->emit_event("physics:explosion", a);
}
static enginefuncs_t g_eng_pre, g_eng_post;
static int GetEngineFunctions(enginefuncs_t *t, int *) {
	memset(&g_eng_pre, 0, sizeof g_eng_pre);
	g_eng_pre.pfnPrecacheModel = eh_PrecacheModel; g_eng_pre.pfnPlaybackEvent = eh_PlaybackEvent;
	g_eng_pre.pfnMessageBegin = eh_MessageBegin; g_eng_pre.pfnWriteByte = eh_WriteByte; g_eng_pre.pfnWriteCoord = eh_WriteCoord;
	memcpy(t, &g_eng_pre, sizeof g_eng_pre); return 1;
}
static int GetEngineFunctions_Post(enginefuncs_t *t, int *) { memset(&g_eng_post, 0, sizeof g_eng_post); g_eng_post.pfnMessageEnd = eh_MessageEnd_Post; memcpy(t, &g_eng_post, sizeof g_eng_post); return 1; }

static void dh_StartFrame() { gpMetaGlobals->mres = MRES_IGNORED; sim_frame(); }
static void dh_ServerDeactivate() { gpMetaGlobals->mres = MRES_IGNORED; sim_map_end(); }
static DLL_FUNCTIONS g_dll_pre;
static int GetEntityAPI2(DLL_FUNCTIONS *t, int *) {
	memset(&g_dll_pre, 0, sizeof g_dll_pre); g_dll_pre.pfnStartFrame = dh_StartFrame; g_dll_pre.pfnServerDeactivate = dh_ServerDeactivate;
	memcpy(t, &g_dll_pre, sizeof g_dll_pre); return 1;
}
static void dh_ServerActivate_Post(edict_t *, int, int) { gpMetaGlobals->mres = MRES_IGNORED; sim_map_start(); }
static DLL_FUNCTIONS g_dll_post;
static int GetEntityAPI2_Post(DLL_FUNCTIONS *t, int *) {
	memset(&g_dll_post, 0, sizeof g_dll_post); g_dll_post.pfnServerActivate = dh_ServerActivate_Post;
	memcpy(t, &g_dll_post, sizeof g_dll_post); return 1;
}

// ---------------------------------------------------------------------------------------------- cvars + console
static cvar_t c_enabled = {(char *)"phys_enabled", (char *)"1", FCVAR_SERVER, 1, nullptr};
static cvar_t c_hz = {(char *)"phys_hz", (char *)"60", 0, 60, nullptr};
static cvar_t c_substeps = {(char *)"phys_substeps", (char *)"4", 0, 4, nullptr};
static cvar_t c_players = {(char *)"phys_players", (char *)"1", 0, 1, nullptr};
static cvar_t c_push = {(char *)"phys_player_push", (char *)"1", 0, 1, nullptr};
static cvar_t c_push_force = {(char *)"phys_push_force", (char *)"1500", 0, 1500, nullptr};
static cvar_t c_player_mass = {(char *)"phys_player_mass", (char *)"80", 0, 80, nullptr};
static cvar_t c_impact = {(char *)"phys_impact_speed", (char *)"400", 0, 400, nullptr};
static cvar_t c_water = {(char *)"phys_water", (char *)"1", 0, 1, nullptr};
static cvar_t c_timescale = {(char *)"phys_timescale", (char *)"1", 0, 1, nullptr};
static cvar_t c_sleep_empty = {(char *)"phys_sleep_empty", (char *)"1", 0, 1, nullptr};
static cvar_t c_max_props = {(char *)"phys_max_props", (char *)"1024", 0, 1024, nullptr};
static cvar_t c_debug = {(char *)"phys_debug", (char *)"0", 0, 0, nullptr};
static cvar_t c_world = {(char *)"phys_world", (char *)"1", 0, 1, nullptr};
static cvar_t c_brush = {(char *)"phys_brush_entities", (char *)"1", 0, 1, nullptr};
static cvar_t c_bbox = {(char *)"phys_bbox_shrink", (char *)"1", 0, 1, nullptr};
static cvar_t c_bullets = {(char *)"phys_bullets", (char *)"1", 0, 1, nullptr};
static cvar_t c_bullet_force = {(char *)"phys_bullet_force", (char *)"1", 0, 1, nullptr};
static cvar_t c_explosions = {(char *)"phys_explosions", (char *)"1", 0, 1, nullptr};
static cvar_t c_ex_radius = {(char *)"phys_explosion_radius", (char *)"350", 0, 350, nullptr};
static cvar_t c_ex_force = {(char *)"phys_explosion_force", (char *)"40000", 0, 40000, nullptr};
static cvar_t c_threads = {(char *)"phys_threads", (char *)"1", 0, 1, nullptr};
static void reg_cvar(cvar_t *c, cvar_t **out) { CVAR_REGISTER(c); *out = CVAR_GET_POINTER(c->name); if (!*out) *out = c; }

static void cmd_phys() {
	const char *a = CMD_ARGV(1);
	if (!strcmp(a, "clear")) {
		std::vector<int> all; for (auto &kv : g_bx) if (kv.second.kind == BK_PROP || kv.second.kind == BK_GHOST) all.push_back(kv.first);
		for (int h : all) bx_remove(h, true);
		SERVER_PRINT(("[physics] removed " + std::to_string(all.size()) + " bodies\n").c_str()); return;
	}
	pc::Stats s = pc::stats();
	char b[512];
	snprintf(b, sizeof b, "[physics] xmod_physics %s (Jolt Physics) | map %s: %s, %d world triangles, %d brush entities\n"
		"[physics] bodies %d (awake %d), joints %d, vehicles %d, holds %d, fields %d | step %.3f ms avg, %.3f ms max, %d steps at %g Hz\n"
		"[physics] usage: phys [info|clear]\n",
		PX_VERSION, gpGlobals ? STRING(gpGlobals->mapname) : "-", bsp_loaded() ? "loaded" : "not loaded", bsp_world_tris(), bsp_brush_bodies(),
		s.bodies, s.active, s.joints, (int)g_cars.size(), (int)g_holds.size(), (int)g_fields.size(), s.step_ms, s.step_ms_max, s.steps, cvf(cv.hz, 60));
	SERVER_PRINT(b);
}

extern "C" {
C_DLLEXPORT void WINAPI GiveFnptrsToDll(enginefuncs_t *eng, globalvars_t *globals) { memcpy(&g_engfuncs, eng, sizeof(enginefuncs_t)); gpGlobals = globals; }
C_DLLEXPORT int Meta_Query(char *, plugin_info_t **pinfo, mutil_funcs_t *mutil) { *pinfo = &Plugin_info; gpMetaUtilFuncs = mutil; return 1; }
C_DLLEXPORT int Meta_Attach(PLUG_LOADTIME, META_FUNCTIONS *t, meta_globals_t *mg, gamedll_funcs_t *gd) {
	gpMetaGlobals = mg; gpGamedllFuncs = gd;
	memset(t, 0, sizeof(META_FUNCTIONS));
	t->pfnGetEngineFunctions = GetEngineFunctions;
	t->pfnGetEngineFunctions_Post = GetEngineFunctions_Post;
	t->pfnGetEntityAPI2 = GetEntityAPI2;
	t->pfnGetEntityAPI2_Post = GetEntityAPI2_Post;
	g_xmod = xmod_ext_connect();
	if (!g_xmod) { LOG_ERROR(PLID, "xmod is not loaded (or too old): list xmod BEFORE xmod_physics in addons/metamod/plugins.ini"); return 0; }
	g_xext = g_xmod->ext_register("xmod_physics", PX_VERSION);
	if (!g_xext) { LOG_ERROR(PLID, "xmod refused to register xmod_physics (loaded twice?)"); return 0; }
	reg_cvar(&c_enabled, &cv.enabled); reg_cvar(&c_hz, &cv.hz); reg_cvar(&c_substeps, &cv.substeps); reg_cvar(&c_players, &cv.players);
	reg_cvar(&c_push, &cv.push); reg_cvar(&c_push_force, &cv.push_force); reg_cvar(&c_player_mass, &cv.player_mass); reg_cvar(&c_impact, &cv.impact_speed);
	reg_cvar(&c_water, &cv.water); reg_cvar(&c_timescale, &cv.timescale); reg_cvar(&c_sleep_empty, &cv.sleep_empty); reg_cvar(&c_max_props, &cv.max_props);
	reg_cvar(&c_debug, &cv.debug); reg_cvar(&c_world, &cv.world); reg_cvar(&c_brush, &cv.brush); reg_cvar(&c_bbox, &cv.bbox_shrink);
	reg_cvar(&c_bullets, &cv.bullets); reg_cvar(&c_bullet_force, &cv.bullet_force); reg_cvar(&c_explosions, &cv.explosions);
	reg_cvar(&c_ex_radius, &cv.ex_radius); reg_cvar(&c_ex_force, &cv.ex_force);
	cvar_t *threads = nullptr; reg_cvar(&c_threads, &threads);
	REG_SVR_COMMAND((char *)"phys", cmd_phys);
	std::string err;
	int nt = (int)cvf(threads, 1); unsigned hw = std::thread::hardware_concurrency(); if (hw && nt > (int)hw - 1) nt = std::max(0, (int)hw - 1);
	if (!pc::init(nt, 4096, err)) { LOG_ERROR(PLID, "physics init failed: %s", err.c_str()); g_xmod->ext_unregister(g_xext); g_xext = nullptr; return 0; }
	if (!api_register()) { g_xmod->ext_unregister(g_xext); g_xext = nullptr; pc::shutdown(); return 0; }
	px_log("xmod_physics %s ready: Jolt Physics, %d worker thread(s), xmod.physics.* + require(\"physics\")", PX_VERSION, nt);
	return 1;
}
C_DLLEXPORT int Meta_Detach(PLUG_LOADTIME, PL_UNLOAD_REASON) {
	if (g_xext) { g_xmod->ext_unregister(g_xext); g_xext = nullptr; }
	g_bx.clear(); g_cars.clear(); g_holds.clear(); g_fields.clear();
	pc::shutdown();
	return 1;
}
}
