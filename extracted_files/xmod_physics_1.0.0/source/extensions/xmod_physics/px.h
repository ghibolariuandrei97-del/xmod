// px.h - engine side of xmod_physics (HLSDK + xmod extension API). Never includes Jolt (see core.h).
#pragma once
#include "mm_sdk.h"
#include "xmod_ext.h"
#include "core.h"
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>
#include <unordered_map>
#ifdef _WIN32
#define strcasecmp _stricmp
#define strncasecmp _strnicmp
#endif
#undef min
#undef max
#include <algorithm>

#define PX_VERSION "1.0.0"
#define PX_NS "physics"

extern const XmodApi *g_xmod;
extern XmodExt *g_xext;
void px_log(const char *fmt, ...);

// ---- value helpers (same style as ModCreator)
struct Args {
	XmodCall *c; int n;
	explicit Args(XmodCall *call) : c(call), n(g_xmod->call_argc(call)) {}
	const XmodValue *v(int i) const { return i < n ? g_xmod->call_arg(c, i) : nullptr; }
	bool has(int i) const { const XmodValue *x = v(i); return x && g_xmod->val_type(x) != XV_NIL; }
	int type(int i) const { const XmodValue *x = v(i); return x ? g_xmod->val_type(x) : XV_NIL; }
	int64_t i(int k, int64_t d = 0) const { const XmodValue *x = v(k); return x ? g_xmod->val_get_int(x, d) : d; }
	float f(int k, float d = 0) const { const XmodValue *x = v(k); return x ? (float)g_xmod->val_get_num(x, d) : d; }
	bool b(int k, bool d = false) const { const XmodValue *x = v(k); if (!x || g_xmod->val_type(x) == XV_NIL) return d;
		if (g_xmod->val_type(x) == XV_BOOL) return g_xmod->val_get_bool(x, d) != 0; return g_xmod->val_get_num(x, 0) != 0; }
	const char *s(int k, const char *d = nullptr) const { const XmodValue *x = v(k); if (!x) return d; const char *r = g_xmod->val_get_str(x, nullptr); return r ? r : d; }
	void ret(XmodValue *r) const { g_xmod->call_return(c, r); }
	void ret_int(int64_t x) const { ret(g_xmod->val_int(x)); }
	void ret_num(double x) const { ret(g_xmod->val_num(x)); }
	void ret_bool(bool x) const { ret(g_xmod->val_bool(x)); }
	void ret_nil() const { ret(g_xmod->val_nil()); }
	void ret_vec(const float *x) const;
	void err(const char *fmt, ...) const;
};
// reading option maps (Lua tables)
struct Opt {
	const XmodValue *m;
	explicit Opt(const XmodValue *map) : m(map && g_xmod->val_type(map) == XV_MAP ? map : nullptr) {}
	const XmodValue *get(const char *k) const { return m ? g_xmod->val_get(m, k) : nullptr; }
	bool has(const char *k) const { const XmodValue *x = get(k); return x && g_xmod->val_type(x) != XV_NIL; }
	float f(const char *k, float d) const { const XmodValue *x = get(k); return x ? (float)g_xmod->val_get_num(x, d) : d; }
	int i(const char *k, int d) const { const XmodValue *x = get(k); return x ? (int)g_xmod->val_get_int(x, d) : d; }
	bool b(const char *k, bool d) const { const XmodValue *x = get(k); if (!x || g_xmod->val_type(x) == XV_NIL) return d;
		if (g_xmod->val_type(x) == XV_BOOL) return g_xmod->val_get_bool(x, d) != 0; return g_xmod->val_get_num(x, 0) != 0; }
	const char *s(const char *k, const char *d) const { const XmodValue *x = get(k); if (!x) return d; const char *r = g_xmod->val_get_str(x, nullptr); return r ? r : d; }
	// vectors: {x,y,z} array, {x=,y=,z=} map, or a number (all three)
	bool vec(const char *k, float *o) const { return vec_of(get(k), o); }
	static bool vec_of(const XmodValue *x, float *o);
};
XmodValue *px_vec(const float *x);
XmodValue *px_vec3(float a, float b, float c);

// ---- entities
edict_t *px_edict(int index);       // live entity or nullptr
inline int px_index(const edict_t *e) { return e ? ENTINDEX(e) : 0; }
bool px_is_player(int ent);
bool px_precached(const char *model);
int  px_free_edicts();            // free entity slots left
void px_note_precache(const char *model);
void px_vec_angles(const float *ang, float *fwd, float *right, float *up);   // AngleVectors

// ---- engine-side body data
enum BodyKind { BK_PROP = 0, BK_PLAYER = 1, BK_BRUSH = 2, BK_GHOST = 3, BK_WHEEL = 4 };
struct BodyX {
	int h = 0;
	int kind = BK_PROP;
	int ent = 0; int serial = 0;
	bool own_ent = false;           // remove the edict together with the body
	bool studio = true;             // studio model (pitch is flipped when rendered)
	bool solid_bbox = false;        // engine box follows the body
	bool sync = true;               // copy transform to the edict
	bool brush_prop = false;        // a brush entity that became dynamic (SOLID_BSP + MOVETYPE_PUSH)
	float vis_off[3] = {0, 0, 0};   // edict origin = body position + R*vis_off
	float buoyancy = 1.0f;          // 0 = no water forces
	float water_drag = 0.5f;
	bool in_water = false; float surface_z = 0, surface_t = -1;
	float last_pos[3] = {1e9f, 0, 0}, last_ang[3] = {0, 0, 0};
	float bbox_shrink = 1.0f;
	int player = 0;                 // BK_PLAYER: player index
	bool ducking = false;
	int model_index = 0;            // BK_BRUSH: bsp model number
	float last_hit = 0;             // throttle for player_hit events
	bool ghosted = false;           // entity made non-solid while its box overlaps a player
	int solid_mode = 0;             // the solid value to restore
};
extern std::unordered_map<int, BodyX> g_bx;
BodyX *bx(int h);
BodyX *bx_by_ent(int ent);
int body_of_ent(int ent);
void bx_remove(int h, bool remove_entity);   // removes body + engine data (+ edict when owned)

// ---- BSP (bsp.cpp)
bool bsp_load(std::string &err);             // current map: world mesh + brush models, water volumes
void bsp_unload();
bool bsp_loaded();
int  bsp_world_tris();
bool bsp_brush_shape(int model, pc::ShapeDesc &out, std::string &err);   // convex decomposition of brush model n
bool bsp_model_bounds(int model, float *mins, float *maxs);
bool bsp_in_water(const float *p);           // world contents or func_water volume
int  bsp_brush_bodies();
void bsp_spawn_brush_bodies();               // kinematic bodies for the map's moving / solid brush entities

// ---- simulation (sim.cpp)
void sim_frame();                            // StartFrame
void sim_map_start();                        // ServerActivate (post)
void sim_map_end();                          // ServerDeactivate
float sim_alpha();
struct Hold { int body, player; float dist, strength, max_speed, drop_dist; };
struct Field { int type; float pos[3], dir[3]; float radius, strength; bool falloff; int id; bool players; };
struct Car { int v, body, driver = 0; float seat[3], exit_side = 1; bool use_key = true; std::vector<int> wheel_ents; float last_use = 0; bool brake_lock = false; float model_off[3] = {0, 0, 0}; };
extern std::vector<Hold> g_holds;
extern std::vector<Field> g_fields;
extern std::unordered_map<int, Car> g_cars;  // vehicle handle -> car
void car_set_driver(Car &c, int player);
int  sim_player_body(int player);
int  px_explode(const float *c, float radius, float force, float up, bool falloff, bool los, int ignore);
void px_sync_entity(BodyX &b, bool force);
extern float g_now;

// ---- cvars
struct Cv { cvar_t *enabled, *hz, *substeps, *players, *push, *push_force, *player_mass, *impact_speed, *water, *timescale,
	*sleep_empty, *max_props, *debug, *world, *brush, *bbox_shrink, *bullets, *bullet_force, *explosions, *ex_radius, *ex_force; };
extern Cv cv;
inline float cvf(cvar_t *c, float d) { return c ? c->value : d; }

// ---- api registration
bool api_register();
