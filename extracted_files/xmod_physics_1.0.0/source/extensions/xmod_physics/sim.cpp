// sim.cpp - the per-frame loop: fixed-rate stepping, players / brush entities / holds / force fields / water / vehicles
// feeding the physics world, and the world feeding the entities back (with interpolation) + Lua events.
#include "px.h"
#include <cstdio>

std::vector<Hold> g_holds;
std::vector<Field> g_fields;
std::unordered_map<int, Car> g_cars;
float g_now = 0;

static float g_last_time = -1, g_acc = 0, g_alpha = 1;
static bool g_map_ready = false;
static int g_player_body[33];
static int g_prev_buttons[33];
float sim_alpha() { return g_alpha; }
int sim_player_body(int p) { return (p >= 1 && p <= 32) ? g_player_body[p] : 0; }

static const float SV_GRAVITY_DEFAULT = 800;
static float sv_gravity() { static cvar_t *g = nullptr; if (!g) g = CVAR_GET_POINTER("sv_gravity"); return g ? g->value : SV_GRAVITY_DEFAULT; }

static void emit(const char *ev, std::initializer_list<XmodValue *> args) {
	XmodValue *a = g_xmod->val_array(); for (XmodValue *v : args) g_xmod->val_push(a, v); g_xmod->emit_event(ev, a);
}

// ------------------------------------------------------------------------------------------------ entity sync
// never trap a player: while the entity's box overlaps a living player it is not solid for the engine
static void ghost_check(BodyX &b, edict_t *e, const float *pos) {
	if (!b.solid_bbox && !b.brush_prop && !b.ghosted) return;
	bool hit = false;
	float mn[3], mx[3];   // the real shape's bounds (a rotated brush model's engine box can be much bigger)
	if (!pc::body_bounds(b.h, mn, mx)) { for (int k = 0; k < 3; k++) { mn[k] = e->v.absmin[k]; mx[k] = e->v.absmax[k]; } }
	for (int i = 1; i <= gpGlobals->maxClients && !hit; i++) {
		edict_t *p = INDEXENT(i); if (!p || p->free || !p->pvPrivateData || p->v.deadflag != DEAD_NO || p->v.solid == SOLID_NOT) continue;
		if (p->v.absmin[0] < mx[0] - 0.5f && p->v.absmax[0] > mn[0] + 0.5f && p->v.absmin[1] < mx[1] - 0.5f && p->v.absmax[1] > mn[1] + 0.5f &&
			p->v.absmin[2] < mx[2] - 0.5f && p->v.absmax[2] > mn[2] + 0.5f) hit = true;
	}
	if (hit && !b.ghosted) { b.ghosted = true; b.solid_mode = e->v.solid; e->v.solid = SOLID_NOT; SET_ORIGIN(e, pos); }
	else if (!hit && b.ghosted) { b.ghosted = false; e->v.solid = b.solid_mode ? b.solid_mode : SOLID_BBOX; SET_ORIGIN(e, pos); }
}
static void render_angles(const BodyX &b, const float *ang, float *out) { out[0] = b.studio ? -ang[0] : ang[0]; out[1] = ang[1]; out[2] = ang[2]; }
void px_sync_entity(BodyX &b, bool force) {
	if (!b.ent || !b.sync) return;
	edict_t *e = px_edict(b.ent); if (!e) return;
	float pos[3], ang[3];
	if (!pc::body_render(b.h, g_alpha, pos, ang)) return;
	if (b.vis_off[0] != 0 || b.vis_off[1] != 0 || b.vis_off[2] != 0) { float o[3]; pc::rotate(ang, b.vis_off, o); for (int k = 0; k < 3; k++) pos[k] += o[k]; }
	bool moved = force || fabsf(pos[0] - b.last_pos[0]) > 0.01f || fabsf(pos[1] - b.last_pos[1]) > 0.01f || fabsf(pos[2] - b.last_pos[2]) > 0.01f;
	bool turned = force || fabsf(ang[0] - b.last_ang[0]) > 0.01f || fabsf(ang[1] - b.last_ang[1]) > 0.01f || fabsf(ang[2] - b.last_ang[2]) > 0.01f;
	if (!moved && !turned) { if (b.ghosted) ghost_check(b, e, e->v.origin); return; }
	memcpy(b.last_pos, pos, sizeof pos); memcpy(b.last_ang, ang, sizeof ang);
	float ra[3]; render_angles(b, ang, ra);
	e->v.angles[0] = ra[0]; e->v.angles[1] = ra[1]; e->v.angles[2] = ra[2];
	if (b.solid_bbox && !b.brush_prop) {
		float mn[3], mx[3];
		if (pc::body_bounds(b.h, mn, mx)) {
			float s = b.bbox_shrink, lo[3], hi[3];
			for (int k = 0; k < 3; k++) { float c = (mn[k] + mx[k]) * 0.5f, hh = (mx[k] - mn[k]) * 0.5f * (k == 2 ? 1.0f : s); lo[k] = c - hh - pos[k]; hi[k] = c + hh - pos[k]; }
			SET_SIZE(e, lo, hi);
		}
	}
	SET_ORIGIN(e, pos);
	ghost_check(b, e, pos);
}

// ------------------------------------------------------------------------------------------------ players
static bool player_alive(edict_t *e) {
	return e && !e->free && e->pvPrivateData && e->v.deadflag == DEAD_NO && e->v.health > 0 && e->v.solid != SOLID_NOT && e->v.movetype != MOVETYPE_NOCLIP;
}
// a capsule a bit thinner than the player's box (so props standing against him are not shoved) whose bottom is lifted 4 units
// (so things on the floor are kicked sideways, not pressed into the ground)
static void player_shape(pc::ShapeDesc &s, edict_t *e) {
	float h = e->v.maxs[2] - e->v.mins[2]; if (h < 16) h = 72;
	s.type = pc::S_CAPSULE; s.radius = 15; s.height = std::max(0.0f, h - 4 - 2 * s.radius);
	s.offset[0] = s.offset[1] = 0; s.offset[2] = 2;
}
static void update_players() {
	bool on = cvf(cv.players, 1) != 0;
	for (int i = 1; i <= gpGlobals->maxClients && i <= 32; i++) {
		edict_t *e = INDEXENT(i);
		bool driving = false; for (auto &kv : g_cars) if (kv.second.driver == i) driving = true;
		bool alive = on && !driving && player_alive(e);
		int h = g_player_body[i];
		if (h && !pc::body_valid(h)) { g_bx.erase(h); h = g_player_body[i] = 0; }
		if (!alive) { if (h) pc::body_set_enabled(h, false); continue; }
		float c[3]; for (int k = 0; k < 3; k++) c[k] = e->v.origin[k] + (e->v.mins[k] + e->v.maxs[k]) * 0.5f;
		bool duck = (e->v.maxs[2] - e->v.mins[2]) < 60;
		if (!h) {
			pc::BodyDesc d; player_shape(d.shape, e); memcpy(d.pos, c, sizeof c);
			d.motion = pc::M_KINEMATIC; d.layer = pc::L_PLAYER; d.ccd = false; d.friction = 0.5f; d.restitution = 0; d.allow_sleep = false;
			std::string err; h = pc::body_create(d, err); if (!h) continue;
			g_player_body[i] = h;
			BodyX &b = g_bx[h]; b.h = h; b.kind = BK_PLAYER; b.player = i; b.ent = i; b.serial = e->serialnumber; b.sync = false; b.buoyancy = 0; b.ducking = duck;
			pc::body_set_user(h, i);
			pc::set_contact_events(h, cvf(cv.impact_speed, 400));
			continue;
		}
		BodyX *b = bx(h);
		pc::body_set_enabled(h, true);
		if (b && b->ducking != duck) { pc::ShapeDesc s; player_shape(s, e); std::string err; pc::body_set_shape(h, s, err); b->ducking = duck; }
		float zero[3] = {0, 0, 0};
		float dx = 0; float cur[3]; if (pc::body_get(h, cur, nullptr, nullptr, nullptr)) { for (int k = 0; k < 3; k++) dx += (cur[k] - c[k]) * (cur[k] - c[k]); }
		if (dx > 128 * 128) pc::body_set_transform(h, c, zero, false);   // teleported / respawned
		else pc::body_move_kinematic(h, c, zero, 0);
		pc::set_contact_events(h, cvf(cv.impact_speed, 400));
	}
}
// a player walking into a solid prop pushes it; a player standing on one weighs it down
static void player_push(float dt) {
	if (cvf(cv.push, 1) == 0) return;
	float force = cvf(cv.push_force, 1500) / pc::UNIT, pmass = cvf(cv.player_mass, 80);   // newtons -> kg*units/s^2
	for (int i = 1; i <= gpGlobals->maxClients && i <= 32; i++) {
		edict_t *e = INDEXENT(i); if (!player_alive(e)) continue;
		bool driving = false; for (auto &kv : g_cars) if (kv.second.driver == i) driving = true; if (driving) continue;
		// standing on a prop
		if ((e->v.flags & FL_ONGROUND) && e->v.groundentity) {
			int gb = body_of_ent(px_index(e->v.groundentity));
			if (gb && pc::body_is_dynamic(gb)) {
				float f[3] = {0, 0, -pmass * sv_gravity()}, at[3] = {e->v.origin[0], e->v.origin[1], e->v.origin[2] + e->v.mins[2]};
				pc::body_add_force(gb, f, at);
			}
		}
		int bt = e->v.button;
		float fm = ((bt & IN_FORWARD) ? 1.0f : 0) - ((bt & IN_BACK) ? 1.0f : 0), sm = ((bt & IN_MOVERIGHT) ? 1.0f : 0) - ((bt & IN_MOVELEFT) ? 1.0f : 0);
		if (fm == 0 && sm == 0) continue;
		float yaw = e->v.v_angle[1] * 0.017453292f, fx = cosf(yaw), fy = sinf(yaw);
		float w[3] = {fx * fm + fy * sm, fy * fm - fx * sm, 0}; float wl = sqrtf(w[0] * w[0] + w[1] * w[1]); if (wl < 0.01f) continue; w[0] /= wl; w[1] /= wl;
		float end[3] = {e->v.origin[0] + w[0] * 8, e->v.origin[1] + w[1] * 8, e->v.origin[2]};
		TraceResult tr; TRACE_HULL(e->v.origin, end, 0, (e->v.flags & FL_DUCKING) ? 3 : 1, e, &tr);
		if (tr.flFraction >= 1 || !tr.pHit) continue;
		int pb = body_of_ent(px_index(tr.pHit)); if (!pb || !pc::body_is_dynamic(pb)) continue;
		float vel[3], com[3], mass = 0;
		if (!pc::body_get(pb, nullptr, nullptr, vel, nullptr) || !pc::body_com(pb, com, &mass) || mass <= 0) continue;
		float want = std::min(e->v.maxspeed > 0 ? e->v.maxspeed : 250.0f, 250.0f) * 0.85f;
		float along = vel[0] * w[0] + vel[1] * w[1];
		if (along >= want) continue;
		float j = std::min(mass * (want - along), force * dt);   // kg*units/s
		float imp[3] = {w[0] * j, w[1] * j, 0};
		float at[3] = {com[0], com[1], std::min(com[2], e->v.origin[2])};
		pc::body_impulse(pb, imp, at);
	}
}

// ------------------------------------------------------------------------------------------------ brush entities follow their edicts
static void update_brushes() {
	std::vector<int> dead;
	for (auto &kv : g_bx) {
		BodyX &b = kv.second; if (b.kind != BK_BRUSH) continue;
		edict_t *e = px_edict(b.ent);
		if (!e || e->serialnumber != b.serial) { dead.push_back(b.h); continue; }
		pc::body_set_enabled(b.h, e->v.solid == SOLID_BSP && !(e->v.effects & EF_NODRAW && e->v.solid != SOLID_BSP));
		float *o = e->v.origin, *a = e->v.angles;
		if (o[0] != b.last_pos[0] || o[1] != b.last_pos[1] || o[2] != b.last_pos[2] || a[0] != b.last_ang[0] || a[1] != b.last_ang[1] || a[2] != b.last_ang[2]) {
			float jump = fabsf(o[0] - b.last_pos[0]) + fabsf(o[1] - b.last_pos[1]) + fabsf(o[2] - b.last_pos[2]);
			if (jump > 256) pc::body_set_transform(b.h, o, a, true); else pc::body_move_kinematic(b.h, o, a, 0);
			memcpy(b.last_pos, o, 12); memcpy(b.last_ang, a, 12);
		} else pc::body_move_kinematic(b.h, o, a, 0);   // keep velocity zero once it stopped
	}
	for (int h : dead) bx_remove(h, false);
}

// ------------------------------------------------------------------------------------------------ holds (gravity gun) / fields / water
static void eye_and_aim(edict_t *e, float *eye, float *fwd) {
	for (int k = 0; k < 3; k++) eye[k] = e->v.origin[k] + e->v.view_ofs[k];
	float r[3], u[3]; px_vec_angles(e->v.v_angle, fwd, r, u);
}
static void update_holds(float dt) {
	for (size_t i = 0; i < g_holds.size();) {
		Hold &hd = g_holds[i]; edict_t *e = px_is_player(hd.player) ? INDEXENT(hd.player) : nullptr;
		float com[3], mass;
		bool ok = e && player_alive(e) && pc::body_is_dynamic(hd.body) && pc::body_com(hd.body, com, &mass);
		float eye[3], fwd[3], err[3], d2 = 0;
		if (ok) {
			eye_and_aim(e, eye, fwd);
			for (int k = 0; k < 3; k++) { err[k] = eye[k] + fwd[k] * hd.dist - com[k]; d2 += err[k] * err[k]; }
			if (d2 > hd.drop_dist * hd.drop_dist) ok = false;
		}
		if (!ok) {
			int pb = sim_player_body(hd.player); if (pb) pc::no_collide(hd.body, pb, false);
			pc::set_contact_events(hd.body, -1);
			emit("physics:hold_lost", {g_xmod->val_int(hd.body), g_xmod->val_int(hd.player)});
			g_holds.erase(g_holds.begin() + i); continue;
		}
		float gain = 14 * hd.strength, v[3], vl = 0;
		for (int k = 0; k < 3; k++) { v[k] = err[k] * gain; vl += v[k] * v[k]; }
		vl = sqrtf(vl); if (vl > hd.max_speed) for (int k = 0; k < 3; k++) v[k] *= hd.max_speed / vl;
		float av[3]; pc::body_get(hd.body, nullptr, nullptr, nullptr, av);
		for (int k = 0; k < 3; k++) av[k] *= 0.85f;
		// keep gravity from sagging the object: the velocity target already pulls it to the aim point
		pc::body_set_velocity(hd.body, v, av);
		(void)dt; i++;
	}
}
static void update_fields(float dt) {
	if (g_fields.empty()) return;
	static std::vector<int> all; pc::body_list(all);
	float g = sv_gravity();
	for (const Field &f : g_fields) {
		for (int h : all) {
			BodyX *b = bx(h); if (b && (b->kind == BK_PLAYER || b->kind == BK_BRUSH)) continue;
			if (!pc::body_is_dynamic(h)) continue;
			float com[3]; if (!pc::body_com(h, com, nullptr)) continue;
			float d[3] = {com[0] - f.pos[0], com[1] - f.pos[1], com[2] - f.pos[2]}, dist = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
			if (f.radius > 0 && dist > f.radius) continue;
			float k = (f.falloff && f.radius > 0) ? 1 - dist / f.radius : 1;
			float a[3] = {0, 0, 0};
			switch (f.type) {
			case 0: for (int q = 0; q < 3; q++) a[q] = f.dir[q] * f.strength * k; break;                                   // wind
			case 1: if (dist > 1) for (int q = 0; q < 3; q++) a[q] = -d[q] / dist * f.strength * k; break;                 // attract (+) / repel (-)
			case 2: { float r2 = sqrtf(d[0] * d[0] + d[1] * d[1]); if (r2 > 1) { a[0] = (-d[1] / r2) * f.strength * k - d[0] / r2 * f.strength * 0.3f * k; a[1] = (d[0] / r2) * f.strength * k - d[1] / r2 * f.strength * 0.3f * k; a[2] = f.dir[2] * f.strength * 0.5f * k; } break; }   // vortex
			case 3: a[2] = g; for (int q = 0; q < 3; q++) a[q] += f.dir[q] * f.strength * k; break;                         // gravity zone (cancels world gravity)
			}
			pc::body_add_accel(h, a, dt);
		}
		if (f.players) for (int i = 1; i <= gpGlobals->maxClients; i++) {
			edict_t *e = INDEXENT(i); if (!player_alive(e)) continue;
			float d[3] = {e->v.origin[0] - f.pos[0], e->v.origin[1] - f.pos[1], e->v.origin[2] - f.pos[2]}, dist = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
			if (f.radius > 0 && dist > f.radius) continue;
			float k = (f.falloff && f.radius > 0) ? 1 - dist / f.radius : 1;
			if (f.type == 0 || f.type == 3) for (int q = 0; q < 3; q++) e->v.velocity[q] += f.dir[q] * f.strength * k * dt;
			else if (f.type == 1 && dist > 1) for (int q = 0; q < 3; q++) e->v.velocity[q] += -d[q] / dist * f.strength * k * dt;
			if (f.type == 3) e->v.velocity[2] += g * dt;
		}
	}
}
static void update_water(float dt) {
	if (cvf(cv.water, 1) == 0) return;
	for (auto &kv : g_bx) {
		BodyX &b = kv.second; if (b.buoyancy <= 0 || (b.kind != BK_PROP && b.kind != BK_GHOST)) continue;
		if (!pc::body_active(b.h) || !pc::body_is_dynamic(b.h)) continue;
		float mn[3], mx[3]; if (!pc::body_bounds(b.h, mn, mx)) continue;
		float probe[3] = {(mn[0] + mx[0]) * 0.5f, (mn[1] + mx[1]) * 0.5f, mn[2] + 1};
		bool wet = bsp_in_water(probe);
		if (wet != b.in_water) { b.in_water = wet; b.surface_t = -1; emit("physics:water", {g_xmod->val_int(b.h), g_xmod->val_bool(wet)}); }
		if (!wet) continue;
		if (b.surface_t < 0 || g_now - b.surface_t > 0.25f) {   // find the water surface above the probe
			float p[3] = {probe[0], probe[1], probe[2]}, lo = probe[2], hi = probe[2];
			int n = 0; do { hi += 16; p[2] = hi; } while (bsp_in_water(p) && ++n < 96);
			for (int it = 0; it < 6; it++) { float m = (lo + hi) * 0.5f; p[2] = m; if (bsp_in_water(p)) lo = m; else hi = m; }
			b.surface_z = (lo + hi) * 0.5f; b.surface_t = g_now;
		}
		float s[3] = {probe[0], probe[1], b.surface_z};
		pc::body_buoyancy(b.h, s, b.buoyancy, b.water_drag, b.water_drag * 0.5f + 0.05f, dt);
	}
}

// ------------------------------------------------------------------------------------------------ vehicles
void car_set_driver(Car &c, int player) {
	if (c.driver == player) return;
	if (c.driver) {   // get out
		edict_t *e = px_is_player(c.driver) ? INDEXENT(c.driver) : nullptr;
		if (e && !e->free) {
			float pos[3], ang[3]; pc::body_get(c.body, pos, ang, nullptr, nullptr);
			float side[3] = {0, 64 * c.exit_side, 8}, w[3]; pc::rotate(ang, side, w);
			float spot[3] = {pos[0] + w[0], pos[1] + w[1], pos[2] + w[2] + 36};
			TraceResult tr; TRACE_HULL(spot, spot, 0, 1, e, &tr);
			if (tr.fStartSolid || tr.fAllSolid) { spot[0] = pos[0]; spot[1] = pos[1]; spot[2] = pos[2] + 96; }
			e->v.movetype = MOVETYPE_WALK; e->v.solid = SOLID_SLIDEBOX; e->v.flags &= ~FL_FROZEN;
			float vel[3]; pc::body_get(c.body, nullptr, nullptr, vel, nullptr);
			SET_ORIGIN(e, spot); e->v.velocity[0] = vel[0]; e->v.velocity[1] = vel[1]; e->v.velocity[2] = vel[2] + 100;
		}
		pc::vehicle_input(c.v, 0, 0, 0, 1);
		emit("physics:vehicle", {g_xmod->val_int(c.v), g_xmod->val_int(c.driver), g_xmod->val_bool(false)});
	}
	c.driver = 0;
	if (player) {
		for (auto &kv : g_cars) if (kv.second.driver == player) car_set_driver(kv.second, 0);
		edict_t *e = INDEXENT(player);
		if (!player_alive(e)) return;
		c.driver = player; e->v.solid = SOLID_NOT; e->v.movetype = MOVETYPE_NOCLIP; e->v.flags |= FL_FROZEN;
		for (auto &h : g_holds) if (h.player == player) h.drop_dist = 0;   // drop what it held
		emit("physics:vehicle", {g_xmod->val_int(c.v), g_xmod->val_int(player), g_xmod->val_bool(true)});
	}
}
static void update_cars_input() {
	for (auto &kv : g_cars) {
		Car &c = kv.second;
		if (!pc::joint_valid(c.v) || !pc::body_valid(c.body)) continue;
		if (c.driver) {
			edict_t *e = INDEXENT(c.driver);
			if (!e || e->free || e->v.deadflag != DEAD_NO || e->v.health <= 0) { c.driver = 0; pc::vehicle_input(c.v, 0, 0, 0, 1); emit("physics:vehicle", {g_xmod->val_int(c.v), g_xmod->val_int(0), g_xmod->val_bool(false)}); continue; }
			int bt = e->v.button;
			float fwd = ((bt & IN_FORWARD) ? 1.0f : 0) - ((bt & IN_BACK) ? 1.0f : 0);
			float right = ((bt & IN_MOVERIGHT) ? 1.0f : 0) - ((bt & IN_MOVELEFT) ? 1.0f : 0);
			float hb = (bt & IN_JUMP) ? 1.0f : 0, brake = 0;
			float speed = 0, rpm = 0; int gear = 0; static std::vector<pc::WheelInfo> wi; pc::vehicle_info(c.v, speed, rpm, gear, wi);
			if (fwd != 0 && speed * fwd < -40) { brake = 1; fwd = 0; }
			pc::vehicle_input(c.v, fwd, right, brake, hb);
		}
	}
}
static void update_cars_post() {
	std::vector<int> dead;
	for (auto &kv : g_cars) {
		Car &c = kv.second;
		if (!pc::joint_valid(c.v) || !pc::body_valid(c.body)) { dead.push_back(kv.first); continue; }
		float pos[3], ang[3];
		pc::body_render(c.body, g_alpha, pos, ang);
		if (c.driver) {
			edict_t *e = INDEXENT(c.driver);
			float s[3]; pc::rotate(ang, c.seat, s);
			float sp[3] = {pos[0] + s[0], pos[1] + s[1], pos[2] + s[2]};
			float vel[3]; pc::body_get(c.body, nullptr, nullptr, vel, nullptr);
			e->v.flags |= FL_FROZEN; e->v.solid = SOLID_NOT; e->v.movetype = MOVETYPE_NOCLIP;
			SET_ORIGIN(e, sp); e->v.velocity[0] = vel[0]; e->v.velocity[1] = vel[1]; e->v.velocity[2] = vel[2];
		}
		if (!c.wheel_ents.empty()) {
			float speed, rpm; int gear; std::vector<pc::WheelInfo> wi;
			if (pc::vehicle_info(c.v, speed, rpm, gear, wi))
				for (size_t w = 0; w < wi.size() && w < c.wheel_ents.size(); w++) {
					edict_t *we = px_edict(c.wheel_ents[w]); if (!we) continue;
					// the wheel transform is from the last step: move it with the interpolated body
					float bp[3], ba[3]; pc::body_get(c.body, bp, ba, nullptr, nullptr);
					float p[3] = {wi[w].pos[0] + pos[0] - bp[0], wi[w].pos[1] + pos[1] - bp[1], wi[w].pos[2] + pos[2] - bp[2]};
					we->v.angles[0] = -wi[w].ang[0]; we->v.angles[1] = wi[w].ang[1]; we->v.angles[2] = wi[w].ang[2];
					SET_ORIGIN(we, p);
				}
		}
	}
	for (int v : dead) {
		Car &c = g_cars[v]; if (c.driver) car_set_driver(c, 0);
		for (int we : c.wheel_ents) { edict_t *e = px_edict(we); if (e) REMOVE_ENTITY(e); }
		g_cars.erase(v);
	}
}
// +use: get in (looking at a car within reach) / get out
static void cars_use() {
	if (g_cars.empty()) return;
	for (int i = 1; i <= gpGlobals->maxClients && i <= 32; i++) {
		edict_t *e = INDEXENT(i); if (!e || e->free || !e->pvPrivateData) continue;
		int bt = e->v.button; bool press = (bt & IN_USE) && !(g_prev_buttons[i] & IN_USE); g_prev_buttons[i] = bt;
		if (!press) continue;
		Car *mine = nullptr; for (auto &kv : g_cars) if (kv.second.driver == i) mine = &kv.second;
		if (mine) { if (mine->use_key && g_now - mine->last_use > 0.5f) { mine->last_use = g_now; car_set_driver(*mine, 0); } continue; }
		if (!player_alive(e)) continue;
		float eye[3], fwd[3]; eye_and_aim(e, eye, fwd);
		float end[3] = {eye[0] + fwd[0] * 110, eye[1] + fwd[1] * 110, eye[2] + fwd[2] * 110};
		pc::Hit hit; if (!pc::raycast(eye, end, 0, true, true, false, hit) || hit.body <= 0) continue;
		for (auto &kv : g_cars) {
			Car &c = kv.second;
			if (c.body == hit.body && c.use_key && !c.driver && g_now - c.last_use > 0.5f) { c.last_use = g_now; car_set_driver(c, i); break; }
		}
	}
}

// ------------------------------------------------------------------------------------------------ events + validity
static void deliver_events() {
	static std::vector<pc::ContactEv> cs; static std::vector<pc::TriggerEv> ts; static std::vector<int> br;
	pc::events(cs, ts, br);
	float hit_gap = 0.25f;
	for (auto &c : cs) {
		BodyX *A = bx(c.a), *B = bx(c.b);
		BodyX *pl = (A && A->kind == BK_PLAYER) ? A : (B && B->kind == BK_PLAYER) ? B : nullptr;
		if (pl) {
			int other = pl == A ? c.b : c.a; if (!c.added) continue;
			BodyX *ob = bx(other); if (!ob || ob->kind == BK_BRUSH) continue;
			if (g_now - pl->last_hit < hit_gap) continue; pl->last_hit = g_now;
			bool held = false; for (auto &h : g_holds) if (h.body == other && h.player == pl->player) held = true; if (held) continue;
			emit("physics:player_hit", {g_xmod->val_int(pl->player), g_xmod->val_int(other), g_xmod->val_num(c.speed), g_xmod->val_num(c.pos[0]), g_xmod->val_num(c.pos[1]), g_xmod->val_num(c.pos[2])});
			continue;
		}
		emit("physics:contact", {g_xmod->val_int(c.a), g_xmod->val_int(c.b), g_xmod->val_num(c.speed), g_xmod->val_num(c.pos[0]), g_xmod->val_num(c.pos[1]), g_xmod->val_num(c.pos[2]),
			g_xmod->val_num(c.normal[0]), g_xmod->val_num(c.normal[1]), g_xmod->val_num(c.normal[2]), g_xmod->val_bool(c.added)});
	}
	for (auto &t : ts) {
		BodyX *o = bx(t.other); int ent = o ? o->ent : 0;
		emit("physics:trigger", {g_xmod->val_int(t.sensor), g_xmod->val_int(t.other), g_xmod->val_int(ent), g_xmod->val_bool(t.enter)});
	}
	for (int j : br) { pc::JointInfo ji; int a = 0, b = 0; if (pc::joint_info(j, ji)) { a = ji.a; b = ji.b; } pc::joint_remove(j);
		emit("physics:joint_break", {g_xmod->val_int(j), g_xmod->val_int(a), g_xmod->val_int(b)}); }
}
static void check_entities() {
	std::vector<std::pair<int, int>> gone;
	for (auto &kv : g_bx) {
		BodyX &b = kv.second; if (b.kind != BK_PROP || !b.ent) continue;
		edict_t *e = px_edict(b.ent); if (!e || e->serialnumber != b.serial) gone.push_back({b.h, b.ent});
	}
	for (auto &g : gone) { bx_remove(g.first, false); emit("physics:removed", {g_xmod->val_int(g.first), g_xmod->val_int(g.second)}); }
}

// ------------------------------------------------------------------------------------------------ the loop
static bool humans_present() {
	for (int i = 1; i <= gpGlobals->maxClients; i++) { edict_t *e = INDEXENT(i); if (e && !e->free && e->pvPrivateData && !(e->v.flags & FL_FAKECLIENT) && e->v.netname && STRING(e->v.netname)[0]) return true; }
	return false;
}
void sim_frame() {
	g_now = gpGlobals->time;
	static bool attempted = false;
	if (!g_map_ready && pc::ready() && !attempted && gpGlobals->mapname && STRING(gpGlobals->mapname)[0]) { attempted = true; sim_map_start(); }   // loaded in the middle of a map
	if (g_map_ready) attempted = true; else if (!gpGlobals->mapname || !STRING(gpGlobals->mapname)[0]) attempted = false;
	if (!g_map_ready || !pc::ready()) { g_last_time = g_now; return; }
	float dt = g_last_time < 0 ? 0 : g_now - g_last_time; g_last_time = g_now;
	if (dt <= 0 || dt > 0.25f) dt = dt > 0.25f ? 0.25f : 0;
	if (cvf(cv.enabled, 1) == 0) return;
	{ static float lastg = -1; float g = sv_gravity(); if (g != lastg) { lastg = g; pc::set_gravity(0, 0, -g); } }
	bool run = !(cvf(cv.sleep_empty, 1) != 0 && !humans_present() && pc::stats().active == 0);
	float hz = std::max(20.0f, std::min(240.0f, cvf(cv.hz, 60))), h = 1.0f / hz;
	int maxsub = std::max(1, std::min(8, (int)cvf(cv.substeps, 4)));
	if (run) {
		g_acc += dt * std::max(0.0f, std::min(4.0f, cvf(cv.timescale, 1)));
		update_players(); update_brushes(); cars_use(); update_cars_input();
		int n = 0;
		while (g_acc >= h && n < maxsub) {
			player_push(h); update_holds(h); update_fields(h); update_water(h);
			pc::step(h, 1); g_acc -= h; n++;
		}
		if (g_acc > h) g_acc = fmodf(g_acc, h);   // too slow to catch up: drop time instead of spiralling
		g_alpha = g_acc / h;
		deliver_events();
	}
	check_entities();
	for (auto &kv : g_bx) if (kv.second.kind == BK_PROP || kv.second.kind == BK_WHEEL) px_sync_entity(kv.second, false);
	update_cars_post();
}
void sim_map_start() {
	g_map_ready = false; g_last_time = -1; g_acc = 0; g_alpha = 1;
	memset(g_player_body, 0, sizeof g_player_body); memset(g_prev_buttons, 0, sizeof g_prev_buttons);
	float g = sv_gravity(); pc::set_gravity(0, 0, -g);
	std::string err;
	if (!bsp_load(err)) px_log("map %s: %s (physics keeps working without world collision)", STRING(gpGlobals->mapname), err.c_str());
	bsp_spawn_brush_bodies();
	g_map_ready = true;
	px_log("map %s: %d world triangles, %d brush entities", STRING(gpGlobals->mapname), bsp_world_tris(), bsp_brush_bodies());
	emit("physics:ready", {g_xmod->val_int(bsp_world_tris()), g_xmod->val_int(bsp_brush_bodies())});
}
void sim_map_end() {
	g_map_ready = false;
	for (auto &kv : g_cars) kv.second.driver = 0;
	g_cars.clear(); g_holds.clear(); g_fields.clear();
	g_bx.clear();
	pc::clear();
	bsp_unload();
	memset(g_player_body, 0, sizeof g_player_body);
}
