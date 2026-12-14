// api.cpp - the Lua functions: xmod.physics.*   (the friendly object layer is lib/physics.lua)
#include "px.h"
#include <studio.h>
#include <cstdio>

#define FN(name) static void f_##name(XmodCall *c, void *)
static bool g_reg_ok = true;
static void reg(const char *name, xmod_sync_fn fn) {
	if (!g_xmod->register_func(g_xext, PX_NS, name, fn, nullptr)) { px_log("cannot register xmod.physics.%s", name); g_reg_ok = false; }
}
static const float DEGR = 0.017453292519943295f;

// ------------------------------------------------------------------------------------------------ shapes from Lua tables
static int layer_of(const char *s, int d) {
	if (!s) return d;
	if (!strcasecmp(s, "prop") || !strcasecmp(s, "moving")) return pc::L_MOVING;
	if (!strcasecmp(s, "debris")) return pc::L_DEBRIS;
	if (!strcasecmp(s, "noplayer") || !strcasecmp(s, "ghost")) return pc::L_NOPLAYER;
	if (!strcasecmp(s, "sensor") || !strcasecmp(s, "trigger")) return pc::L_SENSOR;
	return d;
}
static const char *layer_name(int l) {
	switch (l) { case pc::L_WORLD: return "world"; case pc::L_MOVING: return "prop"; case pc::L_DEBRIS: return "debris"; case pc::L_PLAYER: return "player";
		case pc::L_SENSOR: return "sensor"; case pc::L_KWORLD: return "brush"; case pc::L_NOPLAYER: return "noplayer"; }
	return "?";
}
static bool studio_bounds(edict_t *e, float *mn, float *mx) {
	if (!e) return false;
	studiohdr_t *h = (studiohdr_t *)GET_MODEL_PTR(e); if (!h) return false;
	if (h->numseq > 0 && h->seqindex > 0) {
		mstudioseqdesc_t *sd = (mstudioseqdesc_t *)((byte *)h + h->seqindex);
		int s = (e->v.sequence >= 0 && e->v.sequence < h->numseq) ? e->v.sequence : 0;
		bool ok = false; for (int k = 0; k < 3; k++) if (sd[s].bbmax[k] - sd[s].bbmin[k] > 0.5f) ok = true;
		if (ok) { for (int k = 0; k < 3; k++) { mn[k] = sd[s].bbmin[k]; mx[k] = sd[s].bbmax[k]; } return true; }
	}
	bool ok = false; for (int k = 0; k < 3; k++) if (h->bbmax[k] - h->bbmin[k] > 0.5f) ok = true;
	if (ok) { for (int k = 0; k < 3; k++) { mn[k] = h->bbmin[k]; mx[k] = h->bbmax[k]; } return true; }
	for (int k = 0; k < 3; k++) if (h->max[k] - h->min[k] > 0.5f) ok = true;
	if (ok) { for (int k = 0; k < 3; k++) { mn[k] = h->min[k]; mx[k] = h->max[k]; } return true; }
	return false;
}
static bool parse_points(const XmodValue *x, std::vector<float> &out) {
	out.clear(); if (!x) return false; int t = g_xmod->val_type(x); if (t != XV_ARRAY) return false;
	size_t n = g_xmod->val_len(x);
	for (size_t i = 0; i < n; i++) {
		const XmodValue *e = g_xmod->val_at(x, i); int et = g_xmod->val_type(e);
		if (et == XV_INT || et == XV_NUM) out.push_back((float)g_xmod->val_get_num(e, 0));
		else { float v[3]; if (Opt::vec_of(e, v)) { out.push_back(v[0]); out.push_back(v[1]); out.push_back(v[2]); } }
	}
	out.resize(out.size() / 3 * 3);
	return out.size() >= 12;
}
// edict: the entity whose (studio or brush) model the "model" shape uses
static bool parse_shape(const Opt &o, pc::ShapeDesc &s, edict_t *e, std::string &err, int depth = 0) {
	if (depth > 4) { err = "shape nested too deep"; return false; }
	const XmodValue *sv = o.get("shape");
	if (sv && g_xmod->val_type(sv) == XV_MAP) return parse_shape(Opt(sv), s, e, err, depth + 1);
	const char *type = o.s("shape", o.s("type", nullptr));
	const char *model = e && e->v.model ? STRING(e->v.model) : nullptr;
	if (!type) type = model ? "model" : (o.has("radius") && !o.has("height") ? "sphere" : "box");
	s = pc::ShapeDesc();
	o.vec("offset", s.offset); o.vec("rotation", s.angles);
	s.convex_radius = o.f("convex_radius", -1);
	float size[3];
	if (!strcasecmp(type, "box")) {
		s.type = pc::S_BOX;
		float mn[3], mx[3];
		if (o.vec("half", s.half)) {}
		else if (o.vec("size", size)) for (int k = 0; k < 3; k++) s.half[k] = size[k] * 0.5f;
		else if (o.vec("mins", mn) && o.vec("maxs", mx)) for (int k = 0; k < 3; k++) { s.half[k] = (mx[k] - mn[k]) * 0.5f; s.offset[k] += (mx[k] + mn[k]) * 0.5f; }
		else { s.half[0] = s.half[1] = s.half[2] = 8; }
	} else if (!strcasecmp(type, "sphere") || !strcasecmp(type, "ball")) {
		s.type = pc::S_SPHERE; s.radius = o.f("radius", o.vec("size", size) ? size[0] * 0.5f : 8);
	} else if (!strcasecmp(type, "capsule")) {
		s.type = pc::S_CAPSULE; s.radius = o.f("radius", 8); float h = o.f("height", 32); s.height = std::max(0.0f, h - 2 * s.radius);
	} else if (!strcasecmp(type, "cylinder")) {
		s.type = pc::S_CYLINDER; s.radius = o.f("radius", 8); s.height = o.f("height", 16);
	} else if (!strcasecmp(type, "hull") || !strcasecmp(type, "convex")) {
		s.type = pc::S_HULL; if (!parse_points(o.get("points"), s.points)) { err = "hull: 'points' needs at least 4 points ({x,y,z},... or flat numbers)"; return false; }
	} else if (!strcasecmp(type, "compound")) {
		s.type = pc::S_COMPOUND; const XmodValue *p = o.get("parts");
		if (!p || g_xmod->val_type(p) != XV_ARRAY || !g_xmod->val_len(p)) { err = "compound: 'parts' must be a list of shapes"; return false; }
		for (size_t i = 0; i < g_xmod->val_len(p); i++) {
			pc::ShapeDesc part; if (!parse_shape(Opt(g_xmod->val_at(p, i)), part, nullptr, err, depth + 1)) { err = "compound part " + std::to_string(i + 1) + ": " + err; return false; }
			s.parts.push_back(std::move(part));
		}
	} else if (!strcasecmp(type, "model") || !strcasecmp(type, "auto")) {
		if (!model) { err = "shape 'model' needs a model"; return false; }
		if (model[0] == '*') { pc::ShapeDesc b; if (!bsp_brush_shape(atoi(model + 1), b, err)) return false; b.offset[0] += s.offset[0]; b.offset[1] += s.offset[1]; b.offset[2] += s.offset[2]; s = b; return true; }
		float mn[3], mx[3]; if (!studio_bounds(e, mn, mx)) { err = std::string("cannot read the bounds of ") + model + " (give the shape yourself)"; return false; }
		float sc = o.f("shape_scale", 1);
		s.type = pc::S_BOX; for (int k = 0; k < 3; k++) { s.half[k] = std::max(1.0f, (mx[k] - mn[k]) * 0.5f * sc); s.offset[k] += (mx[k] + mn[k]) * 0.5f; }
	} else { err = std::string("unknown shape '") + type + "' (box sphere capsule cylinder hull compound model)"; return false; }
	return true;
}

// ------------------------------------------------------------------------------------------------ bodies
static int count_props() { int n = 0; for (auto &kv : g_bx) if (kv.second.kind == BK_PROP || kv.second.kind == BK_GHOST) n++; return n; }
static void apply_render(const Opt &o, edict_t *e) {
	if (o.has("body")) e->v.body = o.i("body", 0);
	if (o.has("skin")) e->v.skin = o.i("skin", 0);
	if (o.has("rendermode")) e->v.rendermode = o.i("rendermode", 0);
	if (o.has("renderamt")) e->v.renderamt = o.f("renderamt", 255);
	if (o.has("renderfx")) e->v.renderfx = o.i("renderfx", 0);
	float c[3]; if (o.vec("rendercolor", c)) { e->v.rendercolor[0] = c[0]; e->v.rendercolor[1] = c[1]; e->v.rendercolor[2] = c[2]; }
	if (o.has("sequence")) { e->v.sequence = o.i("sequence", 0); e->v.framerate = o.f("framerate", 1); e->v.animtime = gpGlobals->time; }
}
static void fill_desc(const Opt &o, pc::BodyDesc &d) {
	const char *m = o.s("motion", "dynamic");
	d.motion = !strcasecmp(m, "static") ? pc::M_STATIC : !strcasecmp(m, "kinematic") ? pc::M_KINEMATIC : pc::M_DYNAMIC;
	o.vec("origin", d.pos); o.vec("angles", d.ang); o.vec("velocity", d.vel); o.vec("avelocity", d.avel);
	d.mass = o.f("mass", 0); d.density = o.f("density", 400); d.friction = o.f("friction", 0.6f);
	d.restitution = o.f("restitution", o.f("bounce", 0.15f));
	d.lin_damp = o.f("damping", 0.05f); d.ang_damp = o.f("angular_damping", 0.1f); d.gravity = o.f("gravity", 1);
	d.ccd = o.b("ccd", true); d.allow_sleep = o.b("sleep", true); d.max_speed = o.f("max_speed", 4000);
	d.group = (uint32_t)o.i("group", 0); d.sensor = o.b("sensor", false);
	d.layer = layer_of(o.s("layer", nullptr), pc::L_MOVING);
	if (d.layer == pc::L_SENSOR) d.sensor = true;
}
static void setup_bx(BodyX &b, const Opt &o, const pc::BodyDesc &d) {
	b.bbox_shrink = o.f("bbox_shrink", cvf(cv.bbox_shrink, 1.0f));
	o.vec("visual_offset", b.vis_off);
	float auto_b = d.mass > 0 ? 1.2f : std::max(0.2f, std::min(3.0f, 1000.0f / std::max(1.0f, d.density)));
	b.buoyancy = d.motion == pc::M_DYNAMIC ? o.f("buoyancy", auto_b) : 0;
	b.water_drag = o.f("water_drag", 0.5f);
	if (o.has("contact")) pc::set_contact_events(b.h, o.f("contact", 100));
}
// physics.create{ shape=..., origin=..., model=..., ... } -> body
FN(create) {
	Args a(c); Opt o(a.v(0));
	if (!o.m) { a.err("physics.create(options): options must be a table"); return; }
	if (!bsp_loaded() && !pc::has_world() && cvf(cv.world, 1) != 0) {}   // no map yet: still allowed (bodies without world)
	if (count_props() >= (int)cvf(cv.max_props, 1024)) { a.err("physics.create: phys_max_props (%d) reached", (int)cvf(cv.max_props, 1024)); return; }
	pc::BodyDesc d; fill_desc(o, d);
	const char *model = o.s("model", nullptr);
	int attach = o.i("entity", 0);
	edict_t *e = nullptr; bool own = false;
	if (attach) { e = px_edict(attach); if (!e || px_is_player(attach)) { a.err("physics.create: entity %d is not a valid non-player entity", attach); return; }
		if (body_of_ent(attach)) { a.err("physics.create: entity %d already has a body", attach); return; } }
	else if (model) {
		if (!px_precached(model) && !o.b("precached", false)) { a.err("physics.create: model '%s' was not precached with physics.precache() (or pass precached=true if you precached it yourself)", model); return; }
		if (px_free_edicts() < 64) { a.err("physics.create: the server is almost out of entities (keeping 64 free so it cannot crash)"); return; }
		e = CREATE_NAMED_ENTITY(ALLOC_STRING("info_target"));
		if (!e) { a.err("physics.create: no free entity"); return; }
		own = true;
		e->v.classname = ALLOC_STRING(o.s("classname", "phys_prop"));
		SET_MODEL(e, model);
	}
	pc::ShapeDesc sd; std::string err;
	if (!parse_shape(o, sd, e, err)) { if (own) REMOVE_ENTITY(e); a.err("physics.create: %s", err.c_str()); return; }
	d.shape = sd;
	int h = pc::body_create(d, err);
	if (!h) { if (own) REMOVE_ENTITY(e); a.err("physics.create: %s", err.c_str()); return; }
	BodyX &b = g_bx[h]; b.h = h; b.kind = e ? BK_PROP : BK_GHOST;
	setup_bx(b, o, d);
	if (e) {
		const char *mdl = e->v.model ? STRING(e->v.model) : "";
		b.ent = px_index(e); b.serial = e->serialnumber; b.own_ent = own; b.studio = mdl[0] != '*';
		pc::body_set_user(h, b.ent);
		const char *solid = o.s("solid", mdl[0] == '*' ? "bsp" : (d.layer == pc::L_DEBRIS || d.sensor ? "none" : "bbox"));
		if (mdl[0] == '*' || !strcasecmp(solid, "bsp")) {
			if (mdl[0] != '*') { pc::body_remove(h); g_bx.erase(h); if (own) REMOVE_ENTITY(e); a.err("physics.create: solid 'bsp' needs a brush model (*n)"); return; }
			b.brush_prop = true; b.solid_bbox = false; e->v.solid = SOLID_BSP; e->v.movetype = MOVETYPE_PUSH;
			e->v.velocity[0] = e->v.velocity[1] = e->v.velocity[2] = 0; e->v.avelocity[0] = e->v.avelocity[1] = e->v.avelocity[2] = 0;
		} else {
			e->v.movetype = MOVETYPE_NOCLIP;
			e->v.velocity[0] = e->v.velocity[1] = e->v.velocity[2] = 0; e->v.avelocity[0] = e->v.avelocity[1] = e->v.avelocity[2] = 0;
			if (!strcasecmp(solid, "bbox")) { e->v.solid = SOLID_BBOX; b.solid_bbox = true; }
			else if (!strcasecmp(solid, "trigger")) { e->v.solid = SOLID_TRIGGER; b.solid_bbox = true; }
			else { e->v.solid = SOLID_NOT; b.solid_bbox = false; }
		}
		if (o.b("damage", true) && !attach) { e->v.takedamage = 1; e->v.health = 1000000; }
		apply_render(o, e);
		if (!b.solid_bbox && !b.brush_prop) { float mn[3] = {-1, -1, -1}, mx[3] = {1, 1, 1}; SET_SIZE(e, mn, mx); }
		px_sync_entity(b, true);
	}
	a.ret_int(h);
}
// physics.from_entity(ent [, options]) -> body : an existing entity (brush or studio model) becomes a physics object
FN(from_entity) {
	Args a(c); int ent = (int)a.i(0); Opt o(a.v(1));
	edict_t *e = px_edict(ent);
	if (!e || px_is_player(ent) || !e->v.model) { a.err("physics.from_entity: %d is not an entity with a model", ent); return; }
	BodyX *old = bx_by_ent(ent);
	if (old && old->kind != BK_BRUSH) { a.ret_int(old->h); return; }   // already physical
	if (old) bx_remove(old->h, false);
	pc::BodyDesc d; fill_desc(o, d);
	for (int k = 0; k < 3; k++) { d.pos[k] = e->v.origin[k]; d.ang[k] = e->v.angles[k]; }
	const char *mdl = STRING(e->v.model);
	bool brush = mdl[0] == '*';
	if (!brush) d.ang[0] = -d.ang[0];   // studio entity angles -> physics angles
	pc::ShapeDesc sd; std::string err;
	if (!parse_shape(o, sd, e, err)) { a.err("physics.from_entity: %s", err.c_str()); return; }
	d.shape = sd;
	int h = pc::body_create(d, err);
	if (!h) { a.err("physics.from_entity: %s", err.c_str()); return; }
	BodyX &b = g_bx[h]; b.h = h; b.kind = BK_PROP; b.ent = ent; b.serial = e->serialnumber; b.own_ent = o.b("own", false); b.studio = !brush;
	setup_bx(b, o, d);
	pc::body_set_user(h, ent);
	if (brush) { b.brush_prop = true; e->v.solid = SOLID_BSP; e->v.movetype = MOVETYPE_PUSH; e->v.velocity[0] = e->v.velocity[1] = e->v.velocity[2] = 0; e->v.avelocity[0] = e->v.avelocity[1] = e->v.avelocity[2] = 0; e->v.nextthink = 0; }
	else { e->v.movetype = MOVETYPE_NOCLIP; e->v.velocity[0] = e->v.velocity[1] = e->v.velocity[2] = 0; if (e->v.solid == SOLID_BBOX || e->v.solid == SOLID_SLIDEBOX) b.solid_bbox = true; }
	px_sync_entity(b, true);
	a.ret_int(h);
}
static int body_arg(const Args &a, int k, const char *fn) {
	int h = (int)a.i(k);
	if (!pc::body_valid(h)) { a.err("physics.%s: invalid body %d", fn, h); return 0; }
	return h;
}
FN(remove) { Args a(c); int h = (int)a.i(0); BodyX *b = bx(h); if (b && b->kind == BK_PLAYER) { a.err("physics.remove: player bodies are managed by the extension"); return; } if (b && b->kind == BK_BRUSH) b = nullptr; bx_remove(h, !a.b(1, false)); a.ret_bool(true); }
FN(valid) { Args a(c); a.ret_bool(pc::body_valid((int)a.i(0))); }
FN(list) {
	Args a(c); XmodValue *arr = g_xmod->val_array(); bool all = a.b(0, false);
	for (auto &kv : g_bx) if (all || kv.second.kind == BK_PROP || kv.second.kind == BK_GHOST) g_xmod->val_push(arr, g_xmod->val_int(kv.first));
	a.ret(arr);
}
FN(entity) { Args a(c); BodyX *b = bx((int)a.i(0)); a.ret_int(b ? b->ent : 0); }
FN(body) { Args a(c); int e = (int)a.i(0); if (px_is_player(e)) { a.ret_int(sim_player_body(e)); return; } a.ret_int(body_of_ent(e)); }
FN(pos) { Args a(c); int h = body_arg(a, 0, "pos"); if (!h) return; float p[3]; pc::body_get(h, p, nullptr, nullptr, nullptr); a.ret_vec(p); }
FN(angles) { Args a(c); int h = body_arg(a, 0, "angles"); if (!h) return; float p[3]; pc::body_get(h, nullptr, p, nullptr, nullptr); a.ret_vec(p); }
FN(velocity) { Args a(c); int h = body_arg(a, 0, "velocity"); if (!h) return; float p[3]; pc::body_get(h, nullptr, nullptr, p, nullptr); a.ret_vec(p); }
FN(avelocity) { Args a(c); int h = body_arg(a, 0, "avelocity"); if (!h) return; float p[3]; pc::body_get(h, nullptr, nullptr, nullptr, p); a.ret_vec(p); }
FN(com) { Args a(c); int h = body_arg(a, 0, "com"); if (!h) return; float p[3]; pc::body_com(h, p, nullptr); a.ret_vec(p); }
FN(teleport) {
	Args a(c); int h = body_arg(a, 0, "teleport"); if (!h) return;
	float p[3] = {a.f(1), a.f(2), a.f(3)}, g[3] = {a.f(4), a.f(5), a.f(6)};
	pc::body_set_transform(h, a.has(1) ? p : nullptr, a.has(4) ? g : nullptr, true);
	if (a.has(7)) { float v[3] = {0, 0, 0}; pc::body_set_velocity(h, v, v); }
	BodyX *b = bx(h); if (b) px_sync_entity(*b, true);
	a.ret_bool(true);
}
FN(set_velocity) { Args a(c); int h = body_arg(a, 0, "set_velocity"); if (!h) return; float v[3] = {a.f(1), a.f(2), a.f(3)}; a.ret_bool(pc::body_set_velocity(h, v, nullptr)); }
FN(set_avelocity) { Args a(c); int h = body_arg(a, 0, "set_avelocity"); if (!h) return; float v[3] = {a.f(1), a.f(2), a.f(3)}; a.ret_bool(pc::body_set_velocity(h, nullptr, v)); }
FN(move) {   // kinematic target
	Args a(c); int h = body_arg(a, 0, "move"); if (!h) return;
	float p[3] = {a.f(1), a.f(2), a.f(3)}, g[3] = {a.f(4), a.f(5), a.f(6)};
	a.ret_bool(pc::body_move_kinematic(h, p, a.has(4) ? g : nullptr, 0));
}
FN(impulse) {
	Args a(c); int h = body_arg(a, 0, "impulse"); if (!h) return;
	float j[3] = {a.f(1), a.f(2), a.f(3)}, at[3] = {a.f(4), a.f(5), a.f(6)};
	a.ret_bool(pc::body_impulse(h, j, a.has(4) ? at : nullptr));
}
FN(push) {   // velocity change (mass independent)
	Args a(c); int h = body_arg(a, 0, "push"); if (!h) return;
	float v[3] = {a.f(1), a.f(2), a.f(3)}; a.ret_bool(pc::body_add_accel(h, v, 1.0f));
}
FN(angular_impulse) { Args a(c); int h = body_arg(a, 0, "angular_impulse"); if (!h) return; float j[3] = {a.f(1), a.f(2), a.f(3)}; a.ret_bool(pc::body_angular_impulse(h, j)); }
FN(force) {
	Args a(c); int h = body_arg(a, 0, "force"); if (!h) return;
	float f[3] = {a.f(1), a.f(2), a.f(3)}, at[3] = {a.f(4), a.f(5), a.f(6)};
	a.ret_bool(pc::body_add_force(h, f, a.has(4) ? at : nullptr));
}
FN(torque) { Args a(c); int h = body_arg(a, 0, "torque"); if (!h) return; float t[3] = {a.f(1), a.f(2), a.f(3)}; a.ret_bool(pc::body_add_torque(h, t)); }
FN(wake) { Args a(c); a.ret_bool(pc::body_wake((int)a.i(0))); }
FN(sleep) { Args a(c); a.ret_bool(pc::body_sleep((int)a.i(0))); }
FN(enable) {
	Args a(c); int h = body_arg(a, 0, "enable"); if (!h) return; bool on = a.b(1, true);
	pc::body_set_enabled(h, on);
	BodyX *b = bx(h);
	if (b && b->ent && b->kind == BK_PROP) { edict_t *e = px_edict(b->ent); if (e) { if (on) e->v.effects &= ~EF_NODRAW; else if (a.b(2, false)) e->v.effects |= EF_NODRAW; } }
	a.ret_bool(true);
}
// physics.set(body, key, value)
FN(set) {
	Args a(c); int h = body_arg(a, 0, "set"); if (!h) return;
	const char *k = a.s(1, ""); BodyX *b = bx(h); std::string err;
	if (!strcmp(k, "motion")) { const char *m = a.s(2, "dynamic"); int mt = !strcasecmp(m, "static") ? pc::M_STATIC : !strcasecmp(m, "kinematic") ? pc::M_KINEMATIC : pc::M_DYNAMIC;
		if (!pc::body_set_motion(h, mt, err)) { a.err("physics.set: %s", err.c_str()); return; } }
	else if (!strcmp(k, "layer")) { int l = layer_of(a.s(2, nullptr), -1); if (l < 0 || l == pc::L_SENSOR) { a.err("physics.set: layer must be prop, debris or noplayer"); return; } pc::body_set_layer(h, l); }
	else if (!strcmp(k, "group")) pc::body_set_group(h, (uint32_t)a.i(2));
	else if (!strcmp(k, "contact")) pc::set_contact_events(h, a.has(2) && !(a.type(2) == XV_BOOL && !a.b(2)) ? a.f(2, 100) : -1);
	else if (!strcmp(k, "buoyancy")) { if (b) b->buoyancy = a.f(2, 1); }
	else if (!strcmp(k, "water_drag")) { if (b) b->water_drag = a.f(2, 0.5f); }
	else if (!strcmp(k, "visual_offset")) { if (b) { float v[3]; if (Opt::vec_of(a.v(2), v)) memcpy(b->vis_off, v, sizeof v); } }
	else if (!strcmp(k, "sync")) { if (b) b->sync = a.b(2, true); }
	else if (!strcmp(k, "studio_angles")) { if (b) { b->studio = a.b(2, true); px_sync_entity(*b, true); } }
	else if (!strcmp(k, "solid")) {
		if (!b || !b->ent || b->brush_prop) { a.err("physics.set: 'solid' needs a body with a studio-model entity"); return; }
		edict_t *e = px_edict(b->ent); const char *s = a.s(2, "bbox");
		if (e) { if (!strcasecmp(s, "bbox")) { e->v.solid = SOLID_BBOX; b->solid_bbox = true; } else if (!strcasecmp(s, "trigger")) { e->v.solid = SOLID_TRIGGER; b->solid_bbox = true; }
			else { e->v.solid = SOLID_NOT; b->solid_bbox = false; float mn[3] = {-1, -1, -1}, mx[3] = {1, 1, 1}; SET_SIZE(e, mn, mx); }
			px_sync_entity(*b, true); }
	}
	else if (!pc::body_set_props(h, k, a.f(2), err)) { a.err("physics.set: %s (also: motion layer group contact buoyancy water_drag visual_offset solid sync)", err.c_str()); return; }
	a.ret_bool(true);
}
FN(shape) {
	Args a(c); int h = body_arg(a, 0, "shape"); if (!h) return;
	BodyX *b = bx(h); edict_t *e = b && b->ent ? px_edict(b->ent) : nullptr;
	pc::ShapeDesc sd; std::string err;
	if (!parse_shape(Opt(a.v(1)), sd, e, err) || !pc::body_set_shape(h, sd, err)) { a.err("physics.shape: %s", err.c_str()); return; }
	a.ret_bool(true);
}
FN(info) {
	Args a(c); int h = (int)a.i(0); pc::BodyInfo bi; if (!pc::body_info(h, bi)) { a.ret_nil(); return; }
	BodyX *b = bx(h);
	XmodValue *m = g_xmod->val_map();
	auto num = [&](const char *k, double v) { g_xmod->val_set(m, k, g_xmod->val_num(v)); };
	num("mass", bi.mass); num("friction", bi.friction); num("restitution", bi.restitution); num("damping", bi.lin_damp); num("angular_damping", bi.ang_damp);
	num("gravity", bi.gravity); num("speed", bi.speed);
	g_xmod->val_set(m, "motion", g_xmod->val_cstr(bi.motion == pc::M_STATIC ? "static" : bi.motion == pc::M_KINEMATIC ? "kinematic" : "dynamic"));
	g_xmod->val_set(m, "layer", g_xmod->val_cstr(layer_name(bi.layer)));
	g_xmod->val_set(m, "group", g_xmod->val_int(bi.group));
	g_xmod->val_set(m, "sleeping", g_xmod->val_bool(bi.sleeping)); g_xmod->val_set(m, "enabled", g_xmod->val_bool(bi.enabled)); g_xmod->val_set(m, "sensor", g_xmod->val_bool(bi.sensor));
	g_xmod->val_set(m, "mins", px_vec(bi.bmin)); g_xmod->val_set(m, "maxs", px_vec(bi.bmax)); g_xmod->val_set(m, "com", px_vec(bi.com));
	if (b) {
		static const char *kinds[] = {"prop", "player", "brush", "ghost", "wheel"};
		g_xmod->val_set(m, "kind", g_xmod->val_cstr(kinds[b->kind])); g_xmod->val_set(m, "entity", g_xmod->val_int(b->ent));
		g_xmod->val_set(m, "in_water", g_xmod->val_bool(b->in_water)); num("buoyancy", b->buoyancy);
		if (b->kind == BK_PLAYER) g_xmod->val_set(m, "player", g_xmod->val_int(b->player));
	}
	a.ret(m);
}
FN(no_collide) { Args a(c); pc::no_collide((int)a.i(0), (int)a.i(1), a.b(2, true)); a.ret_bool(true); }

// ------------------------------------------------------------------------------------------------ joints
static int joint_type(const char *s) {
	if (!s) return -1;
	if (!strcasecmp(s, "fixed") || !strcasecmp(s, "weld")) return pc::J_FIXED;
	if (!strcasecmp(s, "point") || !strcasecmp(s, "ball")) return pc::J_POINT;
	if (!strcasecmp(s, "hinge")) return pc::J_HINGE;
	if (!strcasecmp(s, "slider")) return pc::J_SLIDER;
	if (!strcasecmp(s, "distance") || !strcasecmp(s, "rope") || !strcasecmp(s, "spring")) return pc::J_DISTANCE;
	if (!strcasecmp(s, "cone")) return pc::J_CONE;
	return -1;
}
FN(joint) {
	Args a(c); Opt o(a.v(0)); if (!o.m) { a.err("physics.joint(options): options must be a table"); return; }
	const char *ts = o.s("type", "point"); pc::JointDesc d; d.type = joint_type(ts);
	if (d.type < 0) { a.err("physics.joint: unknown type '%s' (fixed point hinge slider distance rope spring cone)", ts); return; }
	d.a = o.i("a", 0); d.b = o.i("b", 0);
	if (d.a && !pc::body_valid(d.a)) { a.err("physics.joint: 'a' is not a valid body"); return; }
	if (d.b && !pc::body_valid(d.b)) { a.err("physics.joint: 'b' is not a valid body"); return; }
	if (!o.vec("point", d.point)) { float p[3]; if (d.a && pc::body_com(d.a, p, nullptr)) memcpy(d.point, p, sizeof p); }
	if (o.vec("point2", d.point2)) d.has_point2 = true; else if (d.type == pc::J_DISTANCE && d.b) { float p[3]; if (pc::body_com(d.b, p, nullptr)) { memcpy(d.point2, p, sizeof p); d.has_point2 = true; } }
	o.vec("axis", d.axis);
	if (o.has("min") || o.has("max")) { d.limits = true; d.min = o.f("min", 0); d.max = o.f("max", 0); }
	if (d.type == pc::J_DISTANCE && !d.limits) {   // a rope: 0..current length ; a spring: fixed current length
		float l = 0; for (int k = 0; k < 3; k++) l += (d.point2[k] - d.point[k]) * (d.point2[k] - d.point[k]); l = sqrtf(l);
		d.limits = true; d.min = !strcasecmp(ts, "rope") ? 0 : o.f("length", l); d.max = o.f("length", l);
	}
	d.spring_hz = o.f("frequency", !strcasecmp(ts, "spring") ? 2.0f : 0); d.spring_damp = o.f("damping", !strcasecmp(ts, "spring") ? 0.3f : 0);
	d.cone_angle = o.f("angle", 45); d.friction = o.f("friction", 0); d.collide = o.b("collide", false); d.break_force = o.f("break_force", 0);
	std::string err; int j = pc::joint_create(d, err);
	if (!j) { a.err("physics.joint: %s", err.c_str()); return; }
	if (o.has("motor")) { std::string e2; pc::joint_motor(j, 1, o.f("motor", 0), o.f("motor_force", 0), e2); }
	a.ret_int(j);
}
FN(joint_remove) { Args a(c); int j = (int)a.i(0); auto it = g_cars.find(j); if (it != g_cars.end()) { if (it->second.driver) car_set_driver(it->second, 0); for (int we : it->second.wheel_ents) { edict_t *e = px_edict(we); if (e) REMOVE_ENTITY(e); } g_cars.erase(it); } pc::joint_remove(j); a.ret_bool(true); }
FN(joint_valid) { Args a(c); a.ret_bool(pc::joint_valid((int)a.i(0))); }
FN(joint_motor) {
	Args a(c); const char *m = a.s(1, "off"); int mode = !strcasecmp(m, "velocity") || !strcasecmp(m, "speed") ? 1 : !strcasecmp(m, "position") || !strcasecmp(m, "angle") ? 2 : 0;
	std::string err; if (!pc::joint_motor((int)a.i(0), mode, a.f(2), a.f(3), err)) { a.err("physics.joint_motor: %s", err.c_str()); return; } a.ret_bool(true);
}
FN(joint_limits) { Args a(c); std::string err; if (!pc::joint_set_limits((int)a.i(0), a.f(1), a.f(2), err)) { a.err("physics.joint_limits: %s", err.c_str()); return; } a.ret_bool(true); }
FN(joint_info) {
	Args a(c); pc::JointInfo ji; if (!pc::joint_info((int)a.i(0), ji)) { a.ret_nil(); return; }
	static const char *names[] = {"fixed", "point", "hinge", "slider", "distance", "cone"};
	XmodValue *m = g_xmod->val_map();
	g_xmod->val_set(m, "type", g_xmod->val_cstr(ji.type < 0 ? "vehicle" : names[ji.type]));
	g_xmod->val_set(m, "a", g_xmod->val_int(ji.a)); g_xmod->val_set(m, "b", g_xmod->val_int(ji.b));
	g_xmod->val_set(m, "value", g_xmod->val_num(ji.value)); g_xmod->val_set(m, "force", g_xmod->val_num(ji.force)); g_xmod->val_set(m, "enabled", g_xmod->val_bool(ji.enabled));
	a.ret(m);
}
FN(joints) { Args a(c); std::vector<int> l; pc::joint_list(l); XmodValue *arr = g_xmod->val_array(); for (int j : l) if (!pc::is_vehicle(j)) g_xmod->val_push(arr, g_xmod->val_int(j)); a.ret(arr); }

// ------------------------------------------------------------------------------------------------ vehicles
FN(vehicle) {
	Args a(c); Opt o(a.v(0)); if (!o.m) { a.err("physics.vehicle(options): options must be a table"); return; }
	pc::VehicleDesc d; d.body = o.i("body", 0);
	if (!pc::body_valid(d.body)) { a.err("physics.vehicle: 'body' must be a dynamic body (create it with physics.create first)"); return; }
	const XmodValue *wl = o.get("wheels");
	if (!wl || g_xmod->val_type(wl) != XV_ARRAY) { a.err("physics.vehicle: 'wheels' must be a list of {pos=, radius=, steer=, drive=, handbrake=}"); return; }
	for (size_t i = 0; i < g_xmod->val_len(wl); i++) {
		Opt w(g_xmod->val_at(wl, i)); pc::WheelDesc wd;
		if (!w.vec("pos", wd.pos)) { a.err("physics.vehicle: wheel %d needs 'pos' (body space: x forward, y left, z up)", (int)i + 1); return; }
		wd.radius = w.f("radius", o.f("wheel_radius", 14)); wd.width = w.f("width", o.f("wheel_width", 8));
		wd.susp_min = w.f("suspension_min", o.f("suspension_min", 2)); wd.susp_max = w.f("suspension_max", o.f("suspension_max", 10));
		wd.susp_hz = w.f("suspension_hz", o.f("suspension_hz", 1.5f)); wd.susp_damp = w.f("suspension_damping", o.f("suspension_damping", 0.5f));
		wd.steer = w.b("steer", wd.pos[0] > 0); wd.drive = w.b("drive", o.b("four_wd", false) ? true : wd.pos[0] <= 0); wd.handbrake = w.b("handbrake", wd.pos[0] <= 0);
		wd.max_steer = w.f("max_steer", o.f("max_steer", 30));
		d.wheels.push_back(wd);
	}
	d.engine_torque = o.f("torque", 500); d.max_rpm = o.f("max_rpm", 6000); d.min_rpm = o.f("min_rpm", 1000);
	d.max_brake = o.f("brake", 1500); d.max_handbrake = o.f("handbrake", 4000); d.gears = o.i("gears", 5); d.max_pitch_roll = o.f("max_tilt", 60);
	std::string err; int v = pc::vehicle_create(d, err);
	if (!v) { a.err("physics.vehicle: %s", err.c_str()); return; }
	Car &car = g_cars[v]; car.v = v; car.body = d.body; car.use_key = o.b("use_key", true);
	if (!o.vec("seat", car.seat)) { car.seat[0] = 0; car.seat[1] = 0; car.seat[2] = 40; }
	car.exit_side = o.f("exit_side", 1);
	const char *wm = o.s("wheel_model", nullptr);
	if (wm) {
		if (!px_precached(wm) && !o.b("precached", false)) { a.err("physics.vehicle: wheel_model '%s' was not precached with physics.precache()", wm); pc::joint_remove(v); g_cars.erase(v); return; }
		for (size_t i = 0; i < d.wheels.size(); i++) {
			if (px_free_edicts() < 64) break;
			edict_t *e = CREATE_NAMED_ENTITY(ALLOC_STRING("info_target")); if (!e) break;
			e->v.classname = ALLOC_STRING("phys_wheel"); SET_MODEL(e, wm); e->v.movetype = MOVETYPE_NOCLIP; e->v.solid = SOLID_NOT;
			car.wheel_ents.push_back(px_index(e));
		}
	}
	a.ret_int(v);
}
FN(vehicle_input) { Args a(c); a.ret_bool(pc::vehicle_input((int)a.i(0), a.f(1), a.f(2), a.f(3), a.f(4))); }
FN(vehicle_info) {
	Args a(c); int v = (int)a.i(0); float speed, rpm; int gear; std::vector<pc::WheelInfo> wi;
	if (!pc::vehicle_info(v, speed, rpm, gear, wi)) { a.ret_nil(); return; }
	XmodValue *m = g_xmod->val_map();
	g_xmod->val_set(m, "speed", g_xmod->val_num(speed)); g_xmod->val_set(m, "rpm", g_xmod->val_num(rpm)); g_xmod->val_set(m, "gear", g_xmod->val_int(gear));
	auto it = g_cars.find(v);
	g_xmod->val_set(m, "driver", g_xmod->val_int(it != g_cars.end() ? it->second.driver : 0));
	g_xmod->val_set(m, "body", g_xmod->val_int(it != g_cars.end() ? it->second.body : 0));
	XmodValue *ws = g_xmod->val_array();
	for (auto &w : wi) { XmodValue *x = g_xmod->val_map(); g_xmod->val_set(x, "pos", px_vec(w.pos)); g_xmod->val_set(x, "angles", px_vec(w.ang)); g_xmod->val_set(x, "contact", g_xmod->val_bool(w.contact)); g_xmod->val_set(x, "rpm", g_xmod->val_num(w.rpm)); g_xmod->val_push(ws, x); }
	g_xmod->val_set(m, "wheels", ws);
	a.ret(m);
}
FN(vehicle_driver) {
	Args a(c); auto it = g_cars.find((int)a.i(0)); if (it == g_cars.end()) { a.err("physics.vehicle_driver: invalid vehicle"); return; }
	if (a.has(1)) { int p = (int)a.i(1); if (p && !px_is_player(p)) { a.err("physics.vehicle_driver: %d is not a player", p); return; } car_set_driver(it->second, p); }
	a.ret_int(it->second.driver);
}
FN(vehicle_of) { Args a(c); int p = (int)a.i(0); for (auto &kv : g_cars) if (kv.second.driver == p || kv.second.body == p) { a.ret_int(kv.first); return; } a.ret_int(0); }

// ------------------------------------------------------------------------------------------------ queries
static XmodValue *hit_value(const pc::Hit &h) {
	XmodValue *m = g_xmod->val_map();
	g_xmod->val_set(m, "body", g_xmod->val_int(h.body));
	BodyX *b = h.body > 0 ? bx(h.body) : nullptr;
	g_xmod->val_set(m, "entity", g_xmod->val_int(b ? b->ent : 0));
	g_xmod->val_set(m, "world", g_xmod->val_bool(h.body == 0 || (b && b->kind == BK_BRUSH)));
	g_xmod->val_set(m, "pos", px_vec(h.pos)); g_xmod->val_set(m, "normal", px_vec(h.normal)); g_xmod->val_set(m, "fraction", g_xmod->val_num(h.fraction));
	return m;
}
FN(raycast) {
	Args a(c); float f[3] = {a.f(0), a.f(1), a.f(2)}, t[3] = {a.f(3), a.f(4), a.f(5)}; Opt o(a.v(6));
	pc::Hit h; if (!pc::raycast(f, t, o.i("ignore", 0), o.b("world", true), o.b("bodies", true), o.b("sensors", false), h)) { a.ret_nil(); return; }
	a.ret(hit_value(h));
}
FN(sweep) {
	Args a(c); float f[3] = {a.f(0), a.f(1), a.f(2)}, t[3] = {a.f(3), a.f(4), a.f(5)}; Opt o(a.v(7));
	pc::Hit h; if (!pc::sweep_sphere(f, t, a.f(6, 4), o.i("ignore", 0), o.b("world", true), h)) { a.ret_nil(); return; }
	a.ret(hit_value(h));
}
static void ret_list(const Args &a, const std::vector<int> &l, bool players) {
	XmodValue *arr = g_xmod->val_array();
	for (int h : l) { BodyX *b = bx(h); if (b && b->kind == BK_PLAYER && !players) continue; g_xmod->val_push(arr, g_xmod->val_int(h)); }
	a.ret(arr);
}
FN(overlap_sphere) { Args a(c); float p[3] = {a.f(0), a.f(1), a.f(2)}; std::vector<int> l; pc::overlap_sphere(p, a.f(3, 32), l, a.b(4, false)); ret_list(a, l, a.b(5, false)); }
FN(overlap_box) {
	Args a(c); float p[3] = {a.f(0), a.f(1), a.f(2)}, hh[3] = {a.f(3), a.f(4), a.f(5)}, g[3] = {a.f(6), a.f(7), a.f(8)};
	std::vector<int> l; pc::overlap_box(p, hh, a.has(6) ? g : nullptr, l, false); ret_list(a, l, false);
}
int px_explode(const float *cpos, float radius, float force, float up, bool falloff, bool los, int ignore) {
	std::vector<int> l; pc::overlap_sphere(cpos, radius, l, false); int n = 0;
	for (int h : l) {
		if (h == ignore) continue;
		BodyX *b = bx(h); if (b && (b->kind == BK_PLAYER || b->kind == BK_BRUSH)) continue;
		float com[3]; if (!pc::body_is_dynamic(h) || !pc::body_com(h, com, nullptr)) continue;
		float d[3] = {com[0] - cpos[0], com[1] - cpos[1], com[2] - cpos[2]}, dist = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
		if (los) { pc::Hit hit; if (pc::raycast(cpos, com, h, true, false, false, hit) && hit.fraction < 0.98f) continue; }
		float k = falloff ? std::max(0.0f, 1 - dist / radius) : 1; if (k <= 0) continue;
		float dir[3]; if (dist > 0.5f) for (int q = 0; q < 3; q++) dir[q] = d[q] / dist; else { dir[0] = dir[1] = 0; dir[2] = 1; }
		dir[2] += up; float l2 = sqrtf(dir[0] * dir[0] + dir[1] * dir[1] + dir[2] * dir[2]); for (int q = 0; q < 3; q++) dir[q] /= l2;
		float imp[3] = {dir[0] * force * k, dir[1] * force * k, dir[2] * force * k};
		// hit slightly off-center for a bit of spin
		float at[3] = {com[0] - dir[0] * 4 + (float)((h * 7919) % 7 - 3), com[1] - dir[1] * 4 + (float)((h * 104729) % 7 - 3), com[2] - dir[2] * 4};
		pc::body_impulse(h, imp, at); n++;
	}
	return n;
}
FN(explode) {
	Args a(c); float p[3] = {a.f(0), a.f(1), a.f(2)}; Opt o(a.v(5));
	a.ret_int(px_explode(p, std::max(1.0f, a.f(3, 256)), a.f(4, 20000), o.f("up", 0.3f), o.b("falloff", true), o.b("los", true), o.i("ignore", 0)));
}

// ------------------------------------------------------------------------------------------------ hold (gravity gun)
FN(hold) {
	Args a(c); int h = body_arg(a, 0, "hold"); if (!h) return; int p = (int)a.i(1);
	if (!px_is_player(p) || !px_edict(p)) { a.err("physics.hold: %d is not a player", p); return; }
	if (!pc::body_is_dynamic(h)) { a.err("physics.hold: only dynamic bodies can be held"); return; }
	for (size_t i = 0; i < g_holds.size();) { if (g_holds[i].body == h || g_holds[i].player == p) { int pb = sim_player_body(g_holds[i].player); if (pb) pc::no_collide(g_holds[i].body, pb, false); g_holds.erase(g_holds.begin() + i); } else i++; }
	Hold hd; hd.body = h; hd.player = p; hd.dist = a.f(2, 80); hd.strength = a.f(3, 1); hd.max_speed = a.f(4, 1200); hd.drop_dist = std::max(64.0f, a.f(5, hd.dist * 3 + 96));
	g_holds.push_back(hd);
	int pb = sim_player_body(p); if (pb) pc::no_collide(h, pb, true);
	pc::body_wake(h);
	a.ret_bool(true);
}
FN(release) {
	Args a(c); int h = (int)a.i(0); float speed = a.f(1, 0); bool found = false;
	for (size_t i = 0; i < g_holds.size(); i++) if (g_holds[i].body == h) {
		int p = g_holds[i].player; int pb = sim_player_body(p); if (pb) pc::no_collide(h, pb, false);
		if (speed != 0) { edict_t *e = px_edict(p); if (e) { float f[3]; px_vec_angles(e->v.v_angle, f, nullptr, nullptr); float v[3] = {f[0] * speed, f[1] * speed, f[2] * speed}; pc::body_add_accel(h, v, 1.0f); } }
		g_holds.erase(g_holds.begin() + i); found = true; break;
	}
	a.ret_bool(found);
}
FN(holder) { Args a(c); int h = (int)a.i(0); for (auto &x : g_holds) if (x.body == h) { a.ret_int(x.player); return; } a.ret_int(0); }
FN(held_by) { Args a(c); int p = (int)a.i(0); for (auto &x : g_holds) if (x.player == p) { a.ret_int(x.body); return; } a.ret_int(0); }

// ------------------------------------------------------------------------------------------------ force fields
static int g_field_id = 0;
FN(field) {
	Args a(c); Opt o(a.v(0)); if (!o.m) { a.err("physics.field(options): options must be a table"); return; }
	const char *t = o.s("type", "wind"); Field f{};
	f.type = !strcasecmp(t, "wind") ? 0 : !strcasecmp(t, "attract") || !strcasecmp(t, "point") ? 1 : !strcasecmp(t, "repel") ? 1 : !strcasecmp(t, "vortex") ? 2 : !strcasecmp(t, "gravity") ? 3 : -1;
	if (f.type < 0) { a.err("physics.field: unknown type '%s' (wind attract repel vortex gravity)", t); return; }
	o.vec("origin", f.pos); if (!o.vec("dir", f.dir)) { f.dir[0] = 1; f.dir[1] = 0; f.dir[2] = 0; if (f.type == 3) { f.dir[0] = 0; } }
	float dl = sqrtf(f.dir[0] * f.dir[0] + f.dir[1] * f.dir[1] + f.dir[2] * f.dir[2]); if (dl > 0.0001f) for (int k = 0; k < 3; k++) f.dir[k] /= dl;
	f.radius = o.f("radius", 0); f.strength = o.f("strength", 400); if (!strcasecmp(t, "repel")) f.strength = -fabsf(f.strength);
	f.falloff = o.b("falloff", true); f.players = o.b("players", false); f.id = ++g_field_id;
	g_fields.push_back(f); a.ret_int(f.id);
}
FN(field_remove) { Args a(c); int id = (int)a.i(0); for (size_t i = 0; i < g_fields.size(); i++) if (g_fields[i].id == id) { g_fields.erase(g_fields.begin() + i); a.ret_bool(true); return; } a.ret_bool(false); }
FN(field_move) { Args a(c); int id = (int)a.i(0); for (auto &f : g_fields) if (f.id == id) { f.pos[0] = a.f(1); f.pos[1] = a.f(2); f.pos[2] = a.f(3); if (a.has(4)) f.strength = a.f(4); a.ret_bool(true); return; } a.ret_bool(false); }

// ------------------------------------------------------------------------------------------------ world / misc
// the Lua library precaches with xmod.precache.model (safe) and then tells us here
FN(note_precache) { Args a(c); const char *m = a.s(0, nullptr); if (!m || !*m) { a.err("physics.note_precache(model)"); return; } px_note_precache(m); a.ret_bool(true); }
FN(precached) { Args a(c); a.ret_bool(px_precached(a.s(0, ""))); }
FN(gravity) {
	Args a(c); static cvar_t *g = nullptr; if (!g) g = CVAR_GET_POINTER("sv_gravity");
	if (a.has(0)) { char b[32]; snprintf(b, sizeof b, "%g", a.f(0)); CVAR_SET_STRING("sv_gravity", b); pc::set_gravity(0, 0, -a.f(0)); }
	a.ret_num(g ? g->value : 800);
}
FN(world) {
	Args a(c); XmodValue *m = g_xmod->val_map();
	g_xmod->val_set(m, "loaded", g_xmod->val_bool(bsp_loaded())); g_xmod->val_set(m, "triangles", g_xmod->val_int(bsp_world_tris()));
	g_xmod->val_set(m, "brush_entities", g_xmod->val_int(bsp_brush_bodies())); g_xmod->val_set(m, "map", g_xmod->val_cstr(gpGlobals ? STRING(gpGlobals->mapname) : ""));
	a.ret(m);
}
FN(in_water) { Args a(c); float p[3] = {a.f(0), a.f(1), a.f(2)}; a.ret_bool(bsp_in_water(p)); }
FN(stats) {
	Args a(c); pc::Stats s = pc::stats(); XmodValue *m = g_xmod->val_map();
	g_xmod->val_set(m, "bodies", g_xmod->val_int(s.bodies)); g_xmod->val_set(m, "awake", g_xmod->val_int(s.active)); g_xmod->val_set(m, "joints", g_xmod->val_int(s.joints));
	g_xmod->val_set(m, "props", g_xmod->val_int(count_props())); g_xmod->val_set(m, "vehicles", g_xmod->val_int((int)g_cars.size()));
	g_xmod->val_set(m, "holds", g_xmod->val_int((int)g_holds.size())); g_xmod->val_set(m, "fields", g_xmod->val_int((int)g_fields.size()));
	g_xmod->val_set(m, "step_ms", g_xmod->val_num(s.step_ms)); g_xmod->val_set(m, "step_ms_max", g_xmod->val_num(s.step_ms_max)); g_xmod->val_set(m, "steps", g_xmod->val_int(s.steps));
	g_xmod->val_set(m, "world_triangles", g_xmod->val_int(s.world_tris));
	if (a.b(0, false)) pc::reset_stats();
	a.ret(m);
}
FN(clear) {
	Args a(c); std::vector<int> all; for (auto &kv : g_bx) if (kv.second.kind == BK_PROP || kv.second.kind == BK_GHOST) all.push_back(kv.first);
	for (int h : all) bx_remove(h, true);
	g_fields.clear(); a.ret_int((int)all.size());
}
FN(version) { Args a(c); a.ret(g_xmod->val_cstr(PX_VERSION)); }
FN(player_body) { Args a(c); a.ret_int(sim_player_body((int)a.i(0))); }
FN(alpha) { Args a(c); a.ret_num(sim_alpha()); }

bool api_register() {
	reg("create", f_create); reg("from_entity", f_from_entity); reg("remove", f_remove); reg("valid", f_valid); reg("list", f_list);
	reg("entity", f_entity); reg("body", f_body); reg("pos", f_pos); reg("angles", f_angles); reg("velocity", f_velocity); reg("avelocity", f_avelocity); reg("com", f_com);
	reg("teleport", f_teleport); reg("set_velocity", f_set_velocity); reg("set_avelocity", f_set_avelocity); reg("move", f_move);
	reg("impulse", f_impulse); reg("push", f_push); reg("angular_impulse", f_angular_impulse); reg("force", f_force); reg("torque", f_torque);
	reg("wake", f_wake); reg("sleep", f_sleep); reg("enable", f_enable); reg("set", f_set); reg("shape", f_shape); reg("info", f_info); reg("no_collide", f_no_collide);
	reg("joint", f_joint); reg("joint_remove", f_joint_remove); reg("joint_valid", f_joint_valid); reg("joint_motor", f_joint_motor); reg("joint_limits", f_joint_limits);
	reg("joint_info", f_joint_info); reg("joints", f_joints);
	reg("vehicle", f_vehicle); reg("vehicle_input", f_vehicle_input); reg("vehicle_info", f_vehicle_info); reg("vehicle_driver", f_vehicle_driver); reg("vehicle_of", f_vehicle_of);
	reg("raycast", f_raycast); reg("sweep", f_sweep); reg("overlap_sphere", f_overlap_sphere); reg("overlap_box", f_overlap_box); reg("explode", f_explode);
	reg("hold", f_hold); reg("release", f_release); reg("holder", f_holder); reg("held_by", f_held_by);
	reg("field", f_field); reg("field_remove", f_field_remove); reg("field_move", f_field_move);
	reg("note_precache", f_note_precache); reg("precached", f_precached); reg("gravity", f_gravity); reg("world", f_world); reg("in_water", f_in_water);
	reg("stats", f_stats); reg("clear", f_clear); reg("version", f_version); reg("player_body", f_player_body); reg("alpha", f_alpha);
	(void)DEGR;
	return g_reg_ok;
}
