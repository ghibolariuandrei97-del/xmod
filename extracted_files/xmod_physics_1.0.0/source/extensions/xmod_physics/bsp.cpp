// bsp.cpp - turns the current map (BSP v30) into physics geometry.
//   * worldspawn (model 0): one static triangle mesh from its faces (water and tool textures skipped)
//   * brush entities (model *n): an exact convex decomposition from the model's own BSP tree (every solid leaf is a convex
//     region = the intersection of the half-spaces on its path) -> compound of convex hulls. Used for kinematic bodies that
//     follow doors / platforms / trains / walls, and by physics.from_entity() to turn a brush entity into a dynamic prop.
#include "px.h"
#include <cstdio>
#include <map>

namespace {
#pragma pack(push, 1)
struct Lump { int ofs, len; };
struct Header { int version; Lump l[15]; };
struct DPlane { float n[3]; float d; int type; };
struct DNode { int plane; short child[2]; short mins[3], maxs[3]; unsigned short firstface, numfaces; };
struct DLeaf { int contents, visofs; short mins[3], maxs[3]; unsigned short firstmark, nummark; unsigned char amb[4]; };
struct DFace { short plane, side; int firstedge; short numedges, texinfo; unsigned char styles[4]; int lightofs; };
struct DEdge { unsigned short v[2]; };
struct DTexinfo { float vecs[2][4]; int miptex, flags; };
struct DModel { float mins[3], maxs[3], origin[3]; int head[4]; int visleafs, firstface, numfaces; };
#pragma pack(pop)
enum { L_ENT = 0, L_PLANES = 1, L_TEX = 2, L_VERTS = 3, L_NODES = 5, L_TEXINFO = 6, L_FACES = 7, L_LEAVES = 10, L_EDGES = 12, L_SURFEDGES = 13, L_MODELS = 14 };

std::vector<unsigned char> g_bsp;
bool g_ok = false;
int g_tris = 0, g_brush_bodies = 0;
std::map<int, pc::ShapeDesc> g_shape_cache;
std::map<int, std::string> g_shape_err;
std::vector<int> g_water_ents;     // func_water edicts (index), checked by their live absmin/absmax

template <class T> const T *lump(int i, int &count) {
	const Header *h = (const Header *)g_bsp.data();
	const Lump &l = h->l[i];
	if (l.ofs < 0 || l.len < 0 || (size_t)l.ofs + (size_t)l.len > g_bsp.size()) { count = 0; return nullptr; }
	count = l.len / (int)sizeof(T); return (const T *)(g_bsp.data() + l.ofs);
}
std::string tex_name(int texinfo) {
	int nti = 0; const DTexinfo *ti = lump<DTexinfo>(L_TEXINFO, nti);
	if (!ti || texinfo < 0 || texinfo >= nti) return "";
	const Header *h = (const Header *)g_bsp.data(); const Lump &l = h->l[L_TEX];
	if (l.len < 4) return "";
	const unsigned char *base = g_bsp.data() + l.ofs; int n = *(const int *)base; int mt = ti[texinfo].miptex;
	if (mt < 0 || mt >= n || 4 + 4 * (mt + 1) > l.len) return "";
	int off = ((const int *)(base + 4))[mt];
	if (off < 0 || off + 16 > l.len) return "";
	char name[17]; memcpy(name, base + off, 16); name[16] = 0;
	for (char *p = name; *p; ++p) *p = (char)tolower((unsigned char)*p);
	return name;
}
bool skip_texture(const std::string &t) {
	if (t.empty()) return false;
	if (t[0] == '!') return true;                                   // water
	static const char *tools[] = {"aaatrigger", "clip", "null", "origin", "hint", "skip", "bevel", "translucent", nullptr};
	for (const char **p = tools; *p; ++p) if (t == *p) return true;
	return false;
}

// ---------------------------------------------------------------------------------------------- convex decomposition
struct HS { double n[3], d; };   // half-space n.x <= d
bool intersect3(const HS &a, const HS &b, const HS &c, double *o) {
	double det = a.n[0] * (b.n[1] * c.n[2] - b.n[2] * c.n[1]) - a.n[1] * (b.n[0] * c.n[2] - b.n[2] * c.n[0]) + a.n[2] * (b.n[0] * c.n[1] - b.n[1] * c.n[0]);
	if (fabs(det) < 1e-9) return false;
	// x = (d1 (n2 x n3) + d2 (n3 x n1) + d3 (n1 x n2)) / det
	double c23[3] = {b.n[1] * c.n[2] - b.n[2] * c.n[1], b.n[2] * c.n[0] - b.n[0] * c.n[2], b.n[0] * c.n[1] - b.n[1] * c.n[0]};
	double c31[3] = {c.n[1] * a.n[2] - c.n[2] * a.n[1], c.n[2] * a.n[0] - c.n[0] * a.n[2], c.n[0] * a.n[1] - c.n[1] * a.n[0]};
	double c12[3] = {a.n[1] * b.n[2] - a.n[2] * b.n[1], a.n[2] * b.n[0] - a.n[0] * b.n[2], a.n[0] * b.n[1] - a.n[1] * b.n[0]};
	for (int k = 0; k < 3; k++) o[k] = (a.d * c23[k] + b.d * c31[k] + c.d * c12[k]) / det;
	return true;
}
void region_points(const std::vector<HS> &hs, std::vector<float> &pts) {
	pts.clear(); size_t n = hs.size(); if (n < 4 || n > 72) return;
	std::vector<double> v;
	for (size_t i = 0; i < n; i++) for (size_t j = i + 1; j < n; j++) for (size_t k = j + 1; k < n; k++) {
		double p[3]; if (!intersect3(hs[i], hs[j], hs[k], p)) continue;
		bool in = true;
		for (size_t m = 0; m < n && in; m++) if (hs[m].n[0] * p[0] + hs[m].n[1] * p[1] + hs[m].n[2] * p[2] > hs[m].d + 0.05) in = false;
		if (!in) continue;
		bool dup = false;
		for (size_t q = 0; q + 2 < v.size() && !dup; q += 3) { double dx = v[q] - p[0], dy = v[q + 1] - p[1], dz = v[q + 2] - p[2]; if (dx * dx + dy * dy + dz * dz < 0.04) dup = true; }
		if (!dup) { v.push_back(p[0]); v.push_back(p[1]); v.push_back(p[2]); }
		if (v.size() > 3 * 256) break;
	}
	if (v.size() < 12) return;
	double mn[3] = {1e18, 1e18, 1e18}, mx[3] = {-1e18, -1e18, -1e18};
	for (size_t q = 0; q < v.size(); q += 3) for (int k = 0; k < 3; k++) { mn[k] = std::min(mn[k], v[q + k]); mx[k] = std::max(mx[k], v[q + k]); }
	for (int k = 0; k < 3; k++) if (mx[k] - mn[k] < 0.5) return;   // a sliver: ignore
	for (double d : v) pts.push_back((float)d);
}
void walk(int node, std::vector<HS> &hs, const DNode *nodes, int nn, const DLeaf *leaves, int nl, const DPlane *planes, int np, pc::ShapeDesc &out, int depth) {
	if (depth > 64 || out.parts.size() > 512) return;
	if (node < 0) {
		int leaf = -1 - node; if (leaf < 0 || leaf >= nl) return;
		if (leaves[leaf].contents != CONTENTS_SOLID) return;
		pc::ShapeDesc part; part.type = pc::S_HULL; region_points(hs, part.points);
		if (part.points.size() >= 12) { part.convex_radius = 0; out.parts.push_back(std::move(part)); }
		return;
	}
	if (node >= nn) return;
	const DNode &nd = nodes[node]; if (nd.plane < 0 || nd.plane >= np) return;
	const DPlane &pl = planes[nd.plane];
	HS front{{-pl.n[0], -pl.n[1], -pl.n[2]}, -pl.d}, back{{pl.n[0], pl.n[1], pl.n[2]}, pl.d};
	hs.push_back(front); walk(nd.child[0], hs, nodes, nn, leaves, nl, planes, np, out, depth + 1); hs.pop_back();
	hs.push_back(back);  walk(nd.child[1], hs, nodes, nn, leaves, nl, planes, np, out, depth + 1); hs.pop_back();
}
bool decompose(int model, pc::ShapeDesc &out, std::string &err) {
	int nm = 0, nn = 0, nl = 0, np = 0;
	const DModel *models = lump<DModel>(L_MODELS, nm); const DNode *nodes = lump<DNode>(L_NODES, nn);
	const DLeaf *leaves = lump<DLeaf>(L_LEAVES, nl); const DPlane *planes = lump<DPlane>(L_PLANES, np);
	if (!models || model <= 0 || model >= nm) { err = "no such brush model"; return false; }
	const DModel &m = models[model];
	std::vector<HS> hs;
	for (int k = 0; k < 3; k++) {   // bounding box of the model, 1 unit bigger
		HS a{{0, 0, 0}, 0}; a.n[k] = 1; a.d = m.maxs[k] + 1; hs.push_back(a);
		HS b{{0, 0, 0}, 0}; b.n[k] = -1; b.d = -(m.mins[k] - 1); hs.push_back(b);
	}
	out = pc::ShapeDesc(); out.type = pc::S_COMPOUND;
	walk(m.head[0], hs, nodes, nn, leaves, nl, planes, np, out, 0);
	if (out.parts.empty()) {   // fall back to the hull of every vertex of its faces
		int nf = 0, ne = 0, nse = 0, nv = 0;
		const DFace *faces = lump<DFace>(L_FACES, nf); const DEdge *edges = lump<DEdge>(L_EDGES, ne);
		const int *se = lump<int>(L_SURFEDGES, nse); const float *verts = (const float *)lump<float>(L_VERTS, nv);
		pc::ShapeDesc hull; hull.type = pc::S_HULL;
		for (int f = m.firstface; f < m.firstface + m.numfaces && f < nf; f++)
			for (int e = faces[f].firstedge; e < faces[f].firstedge + faces[f].numedges && e < nse; e++) {
				int s = se[e]; int vi = s >= 0 ? (s < ne ? edges[s].v[0] : -1) : (-s < ne ? edges[-s].v[1] : -1);
				if (vi >= 0 && vi * 3 + 2 < nv) for (int k = 0; k < 3; k++) hull.points.push_back(verts[vi * 3 + k]);
			}
		if (hull.points.size() < 12) { err = "brush model has no solid geometry"; return false; }
		out.parts.push_back(std::move(hull));
	}
	return true;
}
bool blacklisted(const char *cls) {
	if (!strncasecmp(cls, "trigger_", 8)) return true;
	static const char *no[] = {"func_water", "func_illusionary", "func_buyzone", "func_bomb_target", "func_hostage_rescue", "func_vip_safetyzone",
		"func_escapezone", "func_ladder", "func_mortar_field", "func_friction", "func_monsterclip", "func_weaponcheck", "env_bubbles", nullptr};
	for (const char **p = no; *p; ++p) if (!strcasecmp(cls, *p)) return true;
	return false;
}
}

bool bsp_loaded() { return g_ok; }
int bsp_world_tris() { return g_tris; }
int bsp_brush_bodies() { return g_brush_bodies; }
void bsp_unload() { g_bsp.clear(); g_bsp.shrink_to_fit(); g_ok = false; g_tris = 0; g_brush_bodies = 0; g_shape_cache.clear(); g_shape_err.clear(); g_water_ents.clear(); }

bool bsp_load(std::string &err) {
	bsp_unload();
	char path[300]; snprintf(path, sizeof path, "maps/%s.bsp", STRING(gpGlobals->mapname));
	int len = 0; byte *data = LOAD_FILE_FOR_ME(path, &len);
	if (!data || len < (int)sizeof(Header)) { if (data) FREE_FILE(data); err = std::string("cannot read ") + path; return false; }
	g_bsp.assign(data, data + len); FREE_FILE(data);
	const Header *h = (const Header *)g_bsp.data();
	if (h->version != 30) { err = "unsupported BSP version " + std::to_string(h->version) + " (GoldSrc maps are 30)"; g_bsp.clear(); return false; }
	g_ok = true;
	if (cvf(cv.world, 1) == 0) { g_tris = 0; return true; }
	int nm = 0, nf = 0, ne = 0, nse = 0, nv = 0;
	const DModel *models = lump<DModel>(L_MODELS, nm); const DFace *faces = lump<DFace>(L_FACES, nf);
	const DEdge *edges = lump<DEdge>(L_EDGES, ne); const int *se = lump<int>(L_SURFEDGES, nse); const float *verts = lump<float>(L_VERTS, nv);
	if (!models || nm < 1 || !faces || !edges || !se || !verts) { err = "map without geometry lumps"; return false; }
	std::vector<float> vout(verts, verts + (nv / 3) * 3);
	std::vector<int> tris, tags;
	std::map<int, bool> skip;   // texinfo -> skip
	const DModel &w = models[0];
	for (int f = w.firstface; f < w.firstface + w.numfaces && f < nf; f++) {
		const DFace &fc = faces[f];
		auto it = skip.find(fc.texinfo);
		bool sk = it != skip.end() ? it->second : (skip[fc.texinfo] = skip_texture(tex_name(fc.texinfo)));
		if (sk || fc.numedges < 3) continue;
		std::vector<int> poly;
		for (int e = fc.firstedge; e < fc.firstedge + fc.numedges && e < nse; e++) {
			int s = se[e]; int vi = s >= 0 ? (s < ne ? edges[s].v[0] : -1) : (-s < ne ? edges[-s].v[1] : -1);
			if (vi < 0 || vi >= nv / 3) { poly.clear(); break; }
			poly.push_back(vi);
		}
		for (size_t k = 1; k + 1 < poly.size(); k++) { tris.push_back(poly[0]); tris.push_back(poly[k]); tris.push_back(poly[k + 1]); tags.push_back(0); }
	}
	g_tris = pc::set_world(vout, tris, tags, err);
	return g_tris > 0;
}
bool bsp_brush_shape(int model, pc::ShapeDesc &out, std::string &err) {
	if (!g_ok) { err = "the map is not loaded"; return false; }
	auto it = g_shape_cache.find(model); if (it != g_shape_cache.end()) { out = it->second; return true; }
	auto ie = g_shape_err.find(model); if (ie != g_shape_err.end()) { err = ie->second; return false; }
	if (!decompose(model, out, err)) { g_shape_err[model] = err; return false; }
	g_shape_cache[model] = out; return true;
}
bool bsp_model_bounds(int model, float *mins, float *maxs) {
	if (!g_ok) return false; int nm = 0; const DModel *m = lump<DModel>(L_MODELS, nm);
	if (!m || model < 0 || model >= nm) return false;
	for (int k = 0; k < 3; k++) { mins[k] = m[model].mins[k]; maxs[k] = m[model].maxs[k]; }
	return true;
}
bool bsp_in_water(const float *p) {
	int c = POINT_CONTENTS(p);
	if (c == CONTENTS_WATER || c == CONTENTS_SLIME || c == CONTENTS_LAVA) return true;
	for (int e : g_water_ents) {
		edict_t *ed = px_edict(e); if (!ed) continue;
		if (p[0] >= ed->v.absmin[0] && p[0] <= ed->v.absmax[0] && p[1] >= ed->v.absmin[1] && p[1] <= ed->v.absmax[1] && p[2] >= ed->v.absmin[2] && p[2] <= ed->v.absmax[2]) return true;
	}
	return false;
}

void bsp_spawn_brush_bodies() {
	g_brush_bodies = 0; g_water_ents.clear();
	if (!g_ok) return;
	bool brushes = cvf(cv.brush, 1) != 0;
	for (int i = gpGlobals->maxClients + 1; i < gpGlobals->maxEntities; i++) {
		edict_t *e = px_edict(i); if (!e || !e->v.model) continue;
		const char *mdl = STRING(e->v.model); if (mdl[0] != '*') continue;
		const char *cls = STRING(e->v.classname);
		if (!strcasecmp(cls, "func_water")) { g_water_ents.push_back(i); continue; }
		if (!brushes || blacklisted(cls) || body_of_ent(i)) continue;
		int model = atoi(mdl + 1);
		pc::ShapeDesc sd; std::string err;
		if (!bsp_brush_shape(model, sd, err)) { if (cvf(cv.debug, 0)) px_log("brush %s (%s): %s", mdl, cls, err.c_str()); continue; }
		pc::BodyDesc d; d.shape = sd; d.motion = pc::M_KINEMATIC; d.layer = pc::L_KWORLD; d.ccd = false; d.friction = 0.8f; d.restitution = 0.1f;
		for (int k = 0; k < 3; k++) { d.pos[k] = e->v.origin[k]; d.ang[k] = e->v.angles[k]; }
		d.active = e->v.solid == SOLID_BSP;
		int h = pc::body_create(d, err);
		if (!h) { if (cvf(cv.debug, 0)) px_log("brush %s (%s): %s", mdl, cls, err.c_str()); continue; }
		BodyX &b = g_bx[h]; b.h = h; b.kind = BK_BRUSH; b.ent = i; b.serial = e->serialnumber; b.studio = false; b.sync = false; b.model_index = model; b.buoyancy = 0;
		memcpy(b.last_pos, d.pos, sizeof d.pos); memcpy(b.last_ang, d.ang, sizeof d.ang);
		pc::body_set_user(h, i);
		g_brush_bodies++;
	}
}
