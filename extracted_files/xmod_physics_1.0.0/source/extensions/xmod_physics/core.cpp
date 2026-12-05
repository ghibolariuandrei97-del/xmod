// core.cpp - the Jolt Physics world. No engine code here (see core.h).
#include <Jolt/Jolt.h>
#include <Jolt/RegisterTypes.h>
#include <Jolt/Core/Factory.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Core/JobSystemThreadPool.h>
#include <Jolt/Core/IssueReporting.h>
#include <Jolt/Physics/PhysicsSettings.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Body/BodyFilter.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/CylinderShape.h>
#include <Jolt/Physics/Collision/Shape/ConvexHullShape.h>
#include <Jolt/Physics/Collision/Shape/MeshShape.h>
#include <Jolt/Physics/Collision/Shape/StaticCompoundShape.h>
#include <Jolt/Physics/Collision/Shape/RotatedTranslatedShape.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/ShapeCast.h>
#include <Jolt/Physics/Collision/CollideShape.h>
#include <Jolt/Physics/Collision/CollisionCollectorImpl.h>
#include <Jolt/Physics/Collision/GroupFilter.h>
#include <Jolt/Physics/Collision/ContactListener.h>
#include <Jolt/Physics/Constraints/FixedConstraint.h>
#include <Jolt/Physics/Constraints/PointConstraint.h>
#include <Jolt/Physics/Constraints/HingeConstraint.h>
#include <Jolt/Physics/Constraints/SliderConstraint.h>
#include <Jolt/Physics/Constraints/DistanceConstraint.h>
#include <Jolt/Physics/Constraints/ConeConstraint.h>
#include <Jolt/Physics/Vehicle/VehicleConstraint.h>
#include <Jolt/Physics/Vehicle/WheeledVehicleController.h>
#include <Jolt/Physics/Vehicle/VehicleCollisionTester.h>
#include "core.h"
#include <chrono>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <mutex>
#include <map>
#include <set>
#include <unordered_map>
#include <unordered_set>

using namespace JPH;

namespace pc {
static const float DEG = 0.017453292519943295f;

// ===================================================================================== layers / filters
namespace BPL { static constexpr BroadPhaseLayer STATIC(0), MOVING(1); static constexpr uint NUM = 2; }
class BPLayers final : public BroadPhaseLayerInterface {
public:
	uint GetNumBroadPhaseLayers() const override { return BPL::NUM; }
	BroadPhaseLayer GetBroadPhaseLayer(ObjectLayer l) const override { return (l == L_WORLD || l == L_KWORLD) ? BPL::STATIC : BPL::MOVING; }
#if defined(JPH_EXTERNAL_PROFILE) || defined(JPH_PROFILE_ENABLED)
	const char *GetBroadPhaseLayerName(BroadPhaseLayer l) const override { return l == BPL::STATIC ? "static" : "moving"; }
#endif
};
// which object layers collide (symmetric table)
static bool g_coll[L_COUNT][L_COUNT];
static void setup_layers() {
	auto on = [](int a, int b) { g_coll[a][b] = g_coll[b][a] = true; };
	for (int a = 0; a < L_COUNT; a++) for (int b = 0; b < L_COUNT; b++) g_coll[a][b] = false;
	// moving props: everything
	on(L_MOVING, L_WORLD); on(L_MOVING, L_KWORLD); on(L_MOVING, L_MOVING); on(L_MOVING, L_DEBRIS); on(L_MOVING, L_PLAYER); on(L_MOVING, L_NOPLAYER);
	// debris: world and big props only (not other debris), pushed by players
	on(L_DEBRIS, L_WORLD); on(L_DEBRIS, L_KWORLD); on(L_DEBRIS, L_PLAYER); on(L_DEBRIS, L_NOPLAYER);
	// props that ignore players
	on(L_NOPLAYER, L_WORLD); on(L_NOPLAYER, L_KWORLD); on(L_NOPLAYER, L_NOPLAYER);
	// sensors see every moving thing
	on(L_SENSOR, L_MOVING); on(L_SENSOR, L_DEBRIS); on(L_SENSOR, L_PLAYER); on(L_SENSOR, L_NOPLAYER);
	// kinematic world (doors, platforms) vs players: nothing (the engine handles that)
}
class ObjVsBP final : public ObjectVsBroadPhaseLayerFilter {
public:
	bool ShouldCollide(ObjectLayer l, BroadPhaseLayer bp) const override {
		if (bp == BPL::STATIC) return g_coll[l][L_WORLD] || g_coll[l][L_KWORLD];
		for (int k = 0; k < L_COUNT; k++) if (k != L_WORLD && k != L_KWORLD && g_coll[l][k]) return true;
		return false;
	}
};
class ObjPair final : public ObjectLayerPairFilter {
public:
	bool ShouldCollide(ObjectLayer a, ObjectLayer b) const override { return a < L_COUNT && b < L_COUNT && g_coll[a][b]; }
};

// pairs that must not collide (joints, no_collide) + groups
static std::unordered_set<uint64_t> g_nocoll;   // key: (min index << 32) | max index   (slot indices)
static inline uint64_t pair_key(uint32_t a, uint32_t b) { if (a > b) std::swap(a, b); return ((uint64_t)a << 32) | b; }
class PairFilter final : public GroupFilter {
public:
	bool CanCollide(const CollisionGroup &a, const CollisionGroup &b) const override {
		if (a.GetGroupID() != CollisionGroup::cInvalidGroup && a.GetGroupID() == b.GetGroupID()) return false;
		if (g_nocoll.empty()) return true;
		return g_nocoll.find(pair_key(a.GetSubGroupID(), b.GetSubGroupID())) == g_nocoll.end();
	}
};

// ===================================================================================== state
struct Slot {
	BodyID id;
	uint16_t gen = 1;
	bool used = false;
	int user = 0;
	float contact_min = -1;
	bool kin_pending = false; float kin_pos[3], kin_q[4];
	float prev_p[3], prev_q[4], cur_p[3], cur_q[4];
	int motion = M_DYNAMIC, layer = L_MOVING;
	uint32_t group = 0;
	bool enabled = true;
};
struct JSlot {
	Ref<Constraint> c;
	uint16_t gen = 1;
	bool used = false;
	int type = 0, a = 0, b = 0, user = 0;
	float break_force = 0;
	bool vehicle = false;
	std::vector<int> wheel_ent;
};
static std::vector<Slot> g_slots(1);          // slot 0 unused
static std::vector<int> g_free;
static std::vector<JSlot> g_joints(1);
static std::vector<int> g_jfree;
static std::vector<int> g_by_jolt;            // BodyID index -> slot index (0 = none / world)

static bool g_ready = false;
static PhysicsSystem *g_ps = nullptr;
static TempAllocatorImpl *g_temp = nullptr;
static JobSystemThreadPool *g_jobs = nullptr;
static BPLayers g_bpl; static ObjVsBP g_ovb; static ObjPair g_op;
static Ref<PairFilter> g_pair;
static BodyID g_world;
static int g_world_tris = 0;
static Stats g_stats{};
static float g_last_dt = 1.0f / 60;

static inline Vec3 V(const float *u) { return Vec3(u[0] * UNIT, u[1] * UNIT, u[2] * UNIT); }
static inline RVec3 RV(const float *u) { return RVec3(u[0] * UNIT, u[1] * UNIT, u[2] * UNIT); }
static inline void out3(Vec3Arg v, float *o) { if (o) { o[0] = v.GetX() / UNIT; o[1] = v.GetY() / UNIT; o[2] = v.GetZ() / UNIT; } }
static inline Vec3 VR(const float *u) { return Vec3(u[0], u[1], u[2]); }   // raw (no unit conversion)

static inline uint16_t gen_of(int h) { return (uint16_t)((uint32_t)h >> 16); }
static inline int idx_of(int h) { return h & 0xFFFF; }
static Slot *slot(int h) {
	int i = idx_of(h); if (h <= 0 || i <= 0 || i >= (int)g_slots.size()) return nullptr;
	Slot &s = g_slots[i]; return (s.used && s.gen == gen_of(h)) ? &s : nullptr;
}
static int handle_of(int i) { return ((int)g_slots[i].gen << 16) | i; }
static int handle_of_body(const BodyID &id) {
	if (id.IsInvalid()) return 0; uint32_t k = id.GetIndex();
	if (k >= g_by_jolt.size()) return 0; int i = g_by_jolt[k]; return i ? handle_of(i) : 0;
}
static JSlot *jslot(int h) {
	int i = idx_of(h); if (h <= 0 || i <= 0 || i >= (int)g_joints.size()) return nullptr;
	JSlot &s = g_joints[i]; return (s.used && s.gen == gen_of(h)) ? &s : nullptr;
}

// ===================================================================================== angles (GoldSrc AngleVectors convention)
// forward = (cp*cy, cp*sy, -sp), left = -right, up ; columns of the body->world rotation matrix: X=forward, Y=left, Z=up
static Mat44 angles_mat(const float *a) {
	float sp = sinf(a[0] * DEG), cp = cosf(a[0] * DEG), sy = sinf(a[1] * DEG), cy = cosf(a[1] * DEG), sr = sinf(a[2] * DEG), cr = cosf(a[2] * DEG);
	Vec3 f(cp * cy, cp * sy, -sp);
	Vec3 l(sr * sp * cy - cr * sy, sr * sp * sy + cr * cy, sr * cp);
	Vec3 u(cr * sp * cy + sr * sy, cr * sp * sy - sr * cy, cr * cp);
	return Mat44(Vec4(f, 0), Vec4(l, 0), Vec4(u, 0), Vec4(0, 0, 0, 1));
}
static Quat angles_quat(const float *a) { return angles_mat(a).GetQuaternion().Normalized(); }
static void quat_angles(QuatArg q, float *a) {
	Mat44 m = Mat44::sRotation(q);
	Vec3 f = m.GetAxisX(), l = m.GetAxisY(), u = m.GetAxisZ();
	float fz = std::max(-1.0f, std::min(1.0f, f.GetZ()));
	a[0] = asinf(-fz) / DEG;
	if (fabsf(fz) < 0.9999f) { a[1] = atan2f(f.GetY(), f.GetX()) / DEG; a[2] = atan2f(l.GetZ(), u.GetZ()) / DEG; }
	else { // gimbal lock: put everything into yaw
		a[1] = atan2f(-l.GetX(), l.GetY()) / DEG; a[2] = 0;
	}
}
void angles_to_quat(const float *ang, float *q) { Quat r = angles_quat(ang); q[0] = r.GetX(); q[1] = r.GetY(); q[2] = r.GetZ(); q[3] = r.GetW(); }
void quat_to_angles(const float *q, float *ang) { quat_angles(Quat(q[0], q[1], q[2], q[3]).Normalized(), ang); }
void rotate(const float *ang, const float *v, float *o) { Vec3 r = angles_quat(ang) * VR(v); o[0] = r.GetX(); o[1] = r.GetY(); o[2] = r.GetZ(); }

// ===================================================================================== Jolt plumbing
static void trace_impl(const char *fmt, ...) { char b[512]; va_list ap; va_start(ap, fmt); vsnprintf(b, sizeof b, fmt, ap); va_end(ap); fprintf(stderr, "[xmod_physics/jolt] %s\n", b); }
#ifdef JPH_ENABLE_ASSERTS
static bool assert_impl(const char *expr, const char *msg, const char *file, uint line) { fprintf(stderr, "[xmod_physics/jolt] assert %s %s (%s:%u)\n", expr, msg ? msg : "", file, line); return false; }
#endif

// ---- contact listener: worker threads -> queues (main thread reads them after the step)
static std::mutex g_evm;
static std::vector<ContactEv> g_contacts;
static std::vector<TriggerEv> g_triggers;
static std::map<uint64_t, int> g_sensor_pairs;   // (sensor handle, other handle) -> subshape contact count
static const size_t MAX_QUEUE = 4096;
class Listener final : public ContactListener {
	void contact(const Body &b1, const Body &b2, const ContactManifold &m, bool added) {
		int h1 = (int)b1.GetUserData(), h2 = (int)b2.GetUserData();
		if (b1.IsSensor() || b2.IsSensor()) {
			if (!added) return;
			int s = b1.IsSensor() ? h1 : h2, o = b1.IsSensor() ? h2 : h1;
			if (!s) return;
			uint64_t k = ((uint64_t)(uint32_t)s << 32) | (uint32_t)o;
			std::lock_guard<std::mutex> lk(g_evm);
			if (g_sensor_pairs[k]++ == 0 && g_triggers.size() < MAX_QUEUE) g_triggers.push_back({s, o, true});
			return;
		}
		float m1 = -1, m2 = -1;
		{ int i1 = idx_of(h1), i2 = idx_of(h2);
		  if (h1 && i1 < (int)g_slots.size()) m1 = g_slots[i1].contact_min;
		  if (h2 && i2 < (int)g_slots.size()) m2 = g_slots[i2].contact_min; }
		if (m1 < 0 && m2 < 0) return;
		RVec3 p = m.GetWorldSpaceContactPointOn1(0);
		Vec3 n = m.mWorldSpaceNormal;
		float sp = fabsf((b2.GetPointVelocity(p) - b1.GetPointVelocity(p)).Dot(n)) / UNIT;
		float need = m1 < 0 ? m2 : (m2 < 0 ? m1 : std::min(m1, m2));
		if (sp < need) return;
		ContactEv e; e.a = h1; e.b = h2; e.speed = sp; e.added = added;
		out3(Vec3(p), e.pos); e.normal[0] = n.GetX(); e.normal[1] = n.GetY(); e.normal[2] = n.GetZ();
		std::lock_guard<std::mutex> lk(g_evm);
		if (g_contacts.size() < MAX_QUEUE) g_contacts.push_back(e);
	}
public:
	void OnContactAdded(const Body &b1, const Body &b2, const ContactManifold &m, ContactSettings &) override { contact(b1, b2, m, true); }
	void OnContactRemoved(const SubShapeIDPair &p) override {
		int h1 = handle_of_body(p.GetBody1ID()), h2 = handle_of_body(p.GetBody2ID());
		std::lock_guard<std::mutex> lk(g_evm);
		for (int pass = 0; pass < 2; pass++) {
			int s = pass ? h2 : h1, o = pass ? h1 : h2; if (!s) continue;
			auto it = g_sensor_pairs.find(((uint64_t)(uint32_t)s << 32) | (uint32_t)o);
			if (it != g_sensor_pairs.end() && --it->second <= 0) { g_sensor_pairs.erase(it); if (g_triggers.size() < MAX_QUEUE) g_triggers.push_back({s, o, false}); }
		}
	}
};
static Listener g_listener;

bool init(int threads, int max_bodies, std::string &err) {
	if (g_ready) return true;
	RegisterDefaultAllocator();
	Trace = trace_impl;
	JPH_IF_ENABLE_ASSERTS(AssertFailed = assert_impl;)
	if (!Factory::sInstance) Factory::sInstance = new Factory();
	RegisterTypes();
	setup_layers();
	g_temp = new TempAllocatorImpl(16 * 1024 * 1024);
	if (threads < 0) threads = 0;
	g_jobs = new JobSystemThreadPool(cMaxPhysicsJobs, cMaxPhysicsBarriers, threads);
	g_ps = new PhysicsSystem();
	if (max_bodies < 64) max_bodies = 64;
	g_ps->Init((uint)max_bodies, 0, (uint)max_bodies * 4, (uint)max_bodies * 4, g_bpl, g_ovb, g_op);
	PhysicsSettings ps = g_ps->GetPhysicsSettings();
	ps.mPenetrationSlop = 0.01f;
	g_ps->SetPhysicsSettings(ps);
	g_ps->SetGravity(Vec3(0, 0, -800 * UNIT));
	g_ps->SetContactListener(&g_listener);
	g_pair = new PairFilter();
	g_by_jolt.assign((size_t)max_bodies + 16, 0);
	g_ready = true; (void)err;
	return true;
}
bool ready() { return g_ready; }

void clear() {
	if (!g_ready) return;
	BodyInterface &bi = g_ps->GetBodyInterface();
	for (size_t i = 1; i < g_joints.size(); i++) if (g_joints[i].used) joint_remove(((int)g_joints[i].gen << 16) | (int)i);
	for (size_t i = 1; i < g_slots.size(); i++) if (g_slots[i].used) body_remove(handle_of((int)i));
	if (!g_world.IsInvalid()) { bi.RemoveBody(g_world); bi.DestroyBody(g_world); g_world = BodyID(); }
	g_world_tris = 0;
	g_nocoll.clear();
	std::lock_guard<std::mutex> lk(g_evm); g_contacts.clear(); g_triggers.clear(); g_sensor_pairs.clear();
}
void shutdown() {
	if (!g_ready) return;
	clear();
	delete g_ps; g_ps = nullptr; delete g_jobs; g_jobs = nullptr; delete g_temp; g_temp = nullptr;
	g_pair = nullptr;
	UnregisterTypes(); delete Factory::sInstance; Factory::sInstance = nullptr;
	g_slots.assign(1, Slot()); g_free.clear(); g_joints.assign(1, JSlot()); g_jfree.clear();
	g_ready = false;
}
void set_gravity(float x, float y, float z) { if (g_ps) g_ps->SetGravity(Vec3(x * UNIT, y * UNIT, z * UNIT)); }
void get_gravity(float *g) { if (g_ps) out3(g_ps->GetGravity(), g); else g[0] = g[1] = 0, g[2] = -800; }

// ===================================================================================== shapes
static RefConst<Shape> make_shape(const ShapeDesc &d, std::string &err, int depth = 0);
static RefConst<Shape> place(RefConst<Shape> s, const ShapeDesc &d, Quat extra = Quat::sIdentity()) {
	bool off = d.offset[0] != 0 || d.offset[1] != 0 || d.offset[2] != 0;
	bool rot = d.angles[0] != 0 || d.angles[1] != 0 || d.angles[2] != 0;
	Quat q = (rot ? angles_quat(d.angles) : Quat::sIdentity()) * extra;
	if (!off && !rot && extra.IsClose(Quat::sIdentity())) return s;
	auto r = RotatedTranslatedShapeSettings(V(d.offset), q, s).Create();
	return r.HasError() ? s : r.Get();
}
static float cradius(const ShapeDesc &d, float minhalf_m) {
	float c = d.convex_radius >= 0 ? d.convex_radius * UNIT : cDefaultConvexRadius;
	return std::max(0.0f, std::min(c, minhalf_m * 0.5f));
}
static RefConst<Shape> make_shape(const ShapeDesc &d, std::string &err, int depth) {
	if (depth > 4) { err = "compound shapes nested too deep"; return nullptr; }
	const Quat y2z = Quat::sRotation(Vec3::sAxisX(), 0.5f * JPH_PI);   // Jolt capsules/cylinders are along Y; ours along Z
	switch (d.type) {
	case S_BOX: {
		Vec3 h(std::max(d.half[0], 0.25f) * UNIT, std::max(d.half[1], 0.25f) * UNIT, std::max(d.half[2], 0.25f) * UNIT);
		auto r = BoxShapeSettings(h, cradius(d, h.ReduceMin())).Create(); if (r.HasError()) { err = r.GetError().c_str(); return nullptr; }
		return place(r.Get(), d);
	}
	case S_SPHERE: {
		auto r = SphereShapeSettings(std::max(d.radius, 0.25f) * UNIT).Create(); if (r.HasError()) { err = r.GetError().c_str(); return nullptr; }
		return place(r.Get(), d);
	}
	case S_CAPSULE: {
		float hh = std::max(d.height * 0.5f, 0.0f);
		RefConst<Shape> s;
		if (hh <= 0.01f) { auto r = SphereShapeSettings(std::max(d.radius, 0.25f) * UNIT).Create(); s = r.Get(); }
		else { auto r = CapsuleShapeSettings(hh * UNIT, std::max(d.radius, 0.25f) * UNIT).Create(); if (r.HasError()) { err = r.GetError().c_str(); return nullptr; } s = r.Get(); }
		return place(s, d, y2z);
	}
	case S_CYLINDER: {
		float hh = std::max(d.height * 0.5f, 0.5f) * UNIT, rad = std::max(d.radius, 0.5f) * UNIT;
		auto r = CylinderShapeSettings(hh, rad, cradius(d, std::min(hh, rad))).Create(); if (r.HasError()) { err = r.GetError().c_str(); return nullptr; }
		return place(r.Get(), d, y2z);
	}
	case S_HULL: {
		if (d.points.size() < 12) { err = "hull needs at least 4 points"; return nullptr; }
		Array<Vec3> pts; pts.reserve(d.points.size() / 3);
		for (size_t i = 0; i + 2 < d.points.size(); i += 3) pts.push_back(V(&d.points[i]));
		ConvexHullShapeSettings hs(pts, d.convex_radius >= 0 ? d.convex_radius * UNIT : 0.01f);
		auto r = hs.Create(); if (r.HasError()) { err = std::string("hull: ") + r.GetError().c_str(); return nullptr; }
		return place(r.Get(), d);
	}
	case S_COMPOUND: {
		if (d.parts.empty()) { err = "compound without parts"; return nullptr; }
		StaticCompoundShapeSettings cs; int n = 0;
		for (const ShapeDesc &p : d.parts) {
			std::string e2; RefConst<Shape> s = make_shape(p, e2, depth + 1);
			if (!s) continue;   // skip degenerate parts (brush slivers)
			cs.AddShape(Vec3::sZero(), Quat::sIdentity(), s); n++;
		}
		if (!n) { err = "compound: no valid part"; return nullptr; }
		if (n == 1) { std::string e2; RefConst<Shape> s; for (const ShapeDesc &p : d.parts) { s = make_shape(p, e2, depth + 1); if (s) break; } return place(s, d); }
		auto r = cs.Create(); if (r.HasError()) { err = r.GetError().c_str(); return nullptr; }
		return place(r.Get(), d);
	}
	case S_MESH: {
		if (d.tris.size() < 3 || d.points.size() < 9) { err = "mesh without triangles"; return nullptr; }
		VertexList vl; vl.reserve(d.points.size() / 3);
		for (size_t i = 0; i + 2 < d.points.size(); i += 3) vl.push_back(Float3(d.points[i] * UNIT, d.points[i + 1] * UNIT, d.points[i + 2] * UNIT));
		IndexedTriangleList tl; tl.reserve(d.tris.size() / 3);
		for (size_t i = 0; i + 2 < d.tris.size(); i += 3) tl.push_back(IndexedTriangle((uint32)d.tris[i], (uint32)d.tris[i + 1], (uint32)d.tris[i + 2], 0));
		MeshShapeSettings ms(vl, tl);
		auto r = ms.Create(); if (r.HasError()) { err = std::string("mesh: ") + r.GetError().c_str(); return nullptr; }
		return place(r.Get(), d);
	}
	}
	err = "unknown shape"; return nullptr;
}

// ===================================================================================== world
int set_world(const std::vector<float> &verts, const std::vector<int> &tris, const std::vector<int> &tags, std::string &err) {
	if (!g_ready) { err = "physics not initialised"; return 0; }
	(void)tags;
	BodyInterface &bi = g_ps->GetBodyInterface();
	if (!g_world.IsInvalid()) { bi.RemoveBody(g_world); bi.DestroyBody(g_world); g_world = BodyID(); g_world_tris = 0; }
	if (tris.size() < 3) { err = "no triangles"; return 0; }
	ShapeDesc d; d.type = S_MESH; d.points = verts; d.tris = tris;
	RefConst<Shape> s = make_shape(d, err); if (!s) return 0;
	BodyCreationSettings bcs(s, RVec3::sZero(), Quat::sIdentity(), EMotionType::Static, L_WORLD);
	bcs.mFriction = 0.7f; bcs.mRestitution = 0.1f; bcs.mUserData = 0;
	Body *b = bi.CreateBody(bcs); if (!b) { err = "out of bodies"; return 0; }
	g_world = b->GetID(); bi.AddBody(g_world, EActivation::DontActivate);
	g_ps->OptimizeBroadPhase();
	g_world_tris = (int)(tris.size() / 3);
	return g_world_tris;
}
bool has_world() { return !g_world.IsInvalid(); }

// ===================================================================================== bodies
static void snapshot(Slot &s, const Body &b, bool both) {
	RVec3 p = b.GetPosition(); Quat q = b.GetRotation();
	if (!both) { memcpy(s.prev_p, s.cur_p, sizeof s.cur_p); memcpy(s.prev_q, s.cur_q, sizeof s.cur_q); }
	s.cur_p[0] = (float)p.GetX() / UNIT; s.cur_p[1] = (float)p.GetY() / UNIT; s.cur_p[2] = (float)p.GetZ() / UNIT;
	s.cur_q[0] = q.GetX(); s.cur_q[1] = q.GetY(); s.cur_q[2] = q.GetZ(); s.cur_q[3] = q.GetW();
	if (both) { memcpy(s.prev_p, s.cur_p, sizeof s.cur_p); memcpy(s.prev_q, s.cur_q, sizeof s.cur_q); }
}
static void snapshot_id(Slot &s, bool both) {
	BodyLockRead lk(g_ps->GetBodyLockInterface(), s.id); if (lk.Succeeded()) snapshot(s, lk.GetBody(), both);
}

int body_create(const BodyDesc &d, std::string &err) {
	if (!g_ready) { err = "physics not initialised"; return 0; }
	RefConst<Shape> shape = make_shape(d.shape, err); if (!shape) return 0;
	EMotionType mt = d.motion == M_STATIC ? EMotionType::Static : d.motion == M_KINEMATIC ? EMotionType::Kinematic : EMotionType::Dynamic;
	if (shape->MustBeStatic() && mt != EMotionType::Static) { err = "mesh shapes can only be static"; return 0; }
	int layer = (d.layer >= 0 && d.layer < L_COUNT) ? d.layer : L_MOVING;
	if (d.sensor) layer = L_SENSOR;
	int i;
	if (!g_free.empty()) { i = g_free.back(); g_free.pop_back(); }
	else { if (g_slots.size() >= 65535) { err = "too many bodies"; return 0; } g_slots.push_back(Slot()); i = (int)g_slots.size() - 1; }
	Slot &s = g_slots[i];
	int h = handle_of(i);
	BodyCreationSettings bcs(shape, RV(d.pos), angles_quat(d.ang), mt, (ObjectLayer)layer);
	bcs.mAllowDynamicOrKinematic = !shape->MustBeStatic();
	bcs.mMotionQuality = d.ccd ? EMotionQuality::LinearCast : EMotionQuality::Discrete;
	bcs.mFriction = d.friction; bcs.mRestitution = d.restitution;
	bcs.mLinearDamping = d.lin_damp; bcs.mAngularDamping = d.ang_damp; bcs.mGravityFactor = d.gravity;
	bcs.mIsSensor = d.sensor; bcs.mAllowSleeping = d.allow_sleep;
	bcs.mMaxLinearVelocity = std::max(1.0f, d.max_speed * UNIT);
	bcs.mMaxAngularVelocity = 0.25f * JPH_PI * 60.0f;
	bcs.mCollideKinematicVsNonDynamic = d.sensor || mt == EMotionType::Kinematic;
	bcs.mUserData = (uint64)(uint32)h;
	bcs.mCollisionGroup = CollisionGroup(g_pair, d.group ? d.group : CollisionGroup::cInvalidGroup, (CollisionGroup::SubGroupID)i);
	if (!shape->MustBeStatic()) {
		MassProperties mp = shape->GetMassProperties();   // density 1000 kg/m^3
		float mass = d.mass > 0 ? d.mass : std::max(0.1f, mp.mMass * d.density / 1000.0f);
		bcs.mOverrideMassProperties = EOverrideMassProperties::CalculateInertia;
		bcs.mMassPropertiesOverride.mMass = mass;
	}
	BodyInterface &bi = g_ps->GetBodyInterface();
	Body *b = bi.CreateBody(bcs);
	if (!b) { g_free.push_back(i); err = "the physics world is full (phys_max_bodies)"; return 0; }
	s.id = b->GetID(); s.used = true; s.user = 0; s.contact_min = -1; s.kin_pending = false; s.motion = d.motion; s.layer = layer; s.group = d.group; s.enabled = d.active;
	uint32_t k = s.id.GetIndex(); if (k >= g_by_jolt.size()) g_by_jolt.resize(k + 64, 0); g_by_jolt[k] = i;
	if (d.active) bi.AddBody(s.id, mt == EMotionType::Static ? EActivation::DontActivate : EActivation::Activate);
	if (mt != EMotionType::Static) bi.SetLinearAndAngularVelocity(s.id, V(d.vel), Vec3(d.avel[0] * DEG, d.avel[1] * DEG, d.avel[2] * DEG));
	snapshot(s, *b, true);
	return h;
}
bool body_valid(int h) { return slot(h) != nullptr; }
void body_remove(int h) {
	Slot *s = slot(h); if (!s) return;
	int i = idx_of(h);
	// joints that reference this body go too
	for (size_t j = 1; j < g_joints.size(); j++) { JSlot &js = g_joints[j]; if (js.used && (js.a == h || js.b == h)) joint_remove(((int)js.gen << 16) | (int)j); }
	BodyInterface &bi = g_ps->GetBodyInterface();
	if (bi.IsAdded(s->id)) bi.RemoveBody(s->id);
	bi.DestroyBody(s->id);
	uint32_t k = s->id.GetIndex(); if (k < g_by_jolt.size()) g_by_jolt[k] = 0;
	for (auto it = g_nocoll.begin(); it != g_nocoll.end();) { if ((uint32_t)(*it >> 32) == (uint32_t)i || (uint32_t)(*it & 0xFFFFFFFF) == (uint32_t)i) it = g_nocoll.erase(it); else ++it; }
	{ std::lock_guard<std::mutex> lk(g_evm);
	  for (auto it = g_sensor_pairs.begin(); it != g_sensor_pairs.end();) { int a = (int)(uint32_t)(it->first >> 32), b = (int)(uint32_t)(it->first & 0xFFFFFFFF);
		if (a == h || b == h) { if (a != h) g_triggers.push_back({a, b, false}); it = g_sensor_pairs.erase(it); } else ++it; } }
	s->used = false; s->gen = (uint16_t)(s->gen + 1 ? s->gen + 1 : 1); s->id = BodyID();
	g_free.push_back(i);
}
int body_count() { int n = 0; for (size_t i = 1; i < g_slots.size(); i++) n += g_slots[i].used; return n; }
void body_list(std::vector<int> &out) { out.clear(); for (size_t i = 1; i < g_slots.size(); i++) if (g_slots[i].used) out.push_back(handle_of((int)i)); }

bool body_get(int h, float *pos, float *ang, float *vel, float *avel) {
	Slot *s = slot(h); if (!s) return false;
	BodyLockRead lk(g_ps->GetBodyLockInterface(), s->id); if (!lk.Succeeded()) return false;
	const Body &b = lk.GetBody();
	if (pos) out3(Vec3(b.GetPosition()), pos);
	if (ang) quat_angles(b.GetRotation(), ang);
	if (vel) out3(b.GetLinearVelocity(), vel);
	if (avel) { Vec3 w = b.GetAngularVelocity(); avel[0] = w.GetX() / DEG; avel[1] = w.GetY() / DEG; avel[2] = w.GetZ() / DEG; }
	return true;
}
bool body_set_transform(int h, const float *pos, const float *ang, bool wake) {
	Slot *s = slot(h); if (!s) return false;
	BodyInterface &bi = g_ps->GetBodyInterface();
	RVec3 p = pos ? RV(pos) : bi.GetPosition(s->id);
	Quat q = ang ? angles_quat(ang) : bi.GetRotation(s->id);
	bi.SetPositionAndRotation(s->id, p, q, wake ? EActivation::Activate : EActivation::DontActivate);
	s->kin_pending = false;
	snapshot_id(*s, true);
	return true;
}
bool body_set_velocity(int h, const float *vel, const float *avel) {
	Slot *s = slot(h); if (!s) return false;
	BodyInterface &bi = g_ps->GetBodyInterface();
	if (bi.GetMotionType(s->id) == EMotionType::Static) return false;
	if (vel) bi.SetLinearVelocity(s->id, V(vel));
	if (avel) bi.SetAngularVelocity(s->id, Vec3(avel[0] * DEG, avel[1] * DEG, avel[2] * DEG));
	if (bi.IsAdded(s->id)) bi.ActivateBody(s->id);
	return true;
}
bool body_move_kinematic(int h, const float *pos, const float *ang, float dt) {
	Slot *s = slot(h); if (!s) return false; (void)dt;
	BodyInterface &bi = g_ps->GetBodyInterface();
	RVec3 p = pos ? RV(pos) : bi.GetPosition(s->id);
	Quat q = ang ? angles_quat(ang) : bi.GetRotation(s->id);
	s->kin_pending = true;
	s->kin_pos[0] = (float)p.GetX(); s->kin_pos[1] = (float)p.GetY(); s->kin_pos[2] = (float)p.GetZ();
	s->kin_q[0] = q.GetX(); s->kin_q[1] = q.GetY(); s->kin_q[2] = q.GetZ(); s->kin_q[3] = q.GetW();
	return true;
}
static bool dyn(Slot *s) { return s && g_ps->GetBodyInterface().GetMotionType(s->id) == EMotionType::Dynamic && s->enabled; }
bool body_impulse(int h, const float *imp, const float *at) {
	Slot *s = slot(h); if (!dyn(s)) return false;
	BodyInterface &bi = g_ps->GetBodyInterface();
	Vec3 j = V(imp);
	if (at) bi.AddImpulse(s->id, j, RV(at)); else bi.AddImpulse(s->id, j);
	return true;
}
bool body_angular_impulse(int h, const float *imp) {
	Slot *s = slot(h); if (!dyn(s)) return false;
	g_ps->GetBodyInterface().AddAngularImpulse(s->id, Vec3(imp[0], imp[1], imp[2]) * (UNIT * UNIT)); return true;
}
bool body_add_force(int h, const float *f, const float *at) {
	Slot *s = slot(h); if (!dyn(s)) return false;
	BodyInterface &bi = g_ps->GetBodyInterface();
	if (at) bi.AddForce(s->id, V(f), RV(at)); else bi.AddForce(s->id, V(f));
	return true;
}
bool body_add_torque(int h, const float *t) {
	Slot *s = slot(h); if (!dyn(s)) return false;
	g_ps->GetBodyInterface().AddTorque(s->id, Vec3(t[0], t[1], t[2]) * (UNIT * UNIT)); return true;
}
bool body_set_props(int h, const char *key, float v, std::string &err) {
	Slot *s = slot(h); if (!s) { err = "invalid body"; return false; }
	BodyInterface &bi = g_ps->GetBodyInterface();
	std::string k = key;
	if (k == "friction") bi.SetFriction(s->id, v);
	else if (k == "restitution" || k == "bounce") bi.SetRestitution(s->id, v);
	else if (k == "gravity") bi.SetGravityFactor(s->id, v);
	else {
		BodyLockWrite lk(g_ps->GetBodyLockInterface(), s->id); if (!lk.Succeeded()) { err = "body locked"; return false; }
		Body &b = lk.GetBody(); MotionProperties *mp = b.GetMotionPropertiesUnchecked();
		if (!mp) { err = "static bodies have no motion properties"; return false; }
		if (k == "lin_damp" || k == "linear_damping") mp->SetLinearDamping(std::max(0.0f, v));
		else if (k == "ang_damp" || k == "angular_damping") mp->SetAngularDamping(std::max(0.0f, v));
		else if (k == "max_speed") mp->SetMaxLinearVelocity(std::max(1.0f, v * UNIT));
		else if (k == "mass") {
			if (v <= 0) { err = "mass must be > 0"; return false; }
			MassProperties m = b.GetShape()->GetMassProperties(); m.ScaleToMass(v);
			mp->SetMassProperties(EAllowedDOFs::All, m);
		}
		else { err = "unknown property '" + k + "' (friction restitution gravity lin_damp ang_damp max_speed mass)"; return false; }
	}
	return true;
}
bool body_set_motion(int h, int motion, std::string &err) {
	Slot *s = slot(h); if (!s) { err = "invalid body"; return false; }
	BodyInterface &bi = g_ps->GetBodyInterface();
	EMotionType mt = motion == M_STATIC ? EMotionType::Static : motion == M_KINEMATIC ? EMotionType::Kinematic : EMotionType::Dynamic;
	{ BodyLockRead lk(g_ps->GetBodyLockInterface(), s->id);
	  if (lk.Succeeded() && !lk.GetBody().CanBeKinematicOrDynamic() && mt != EMotionType::Static) { err = "this body was created static and cannot move"; return false; } }
	bi.SetMotionType(s->id, mt, EActivation::Activate); s->motion = motion; return true;
}
bool body_set_layer(int h, int layer) { Slot *s = slot(h); if (!s || layer < 0 || layer >= L_COUNT) return false; g_ps->GetBodyInterface().SetObjectLayer(s->id, (ObjectLayer)layer); s->layer = layer; return true; }
bool body_set_group(int h, uint32_t group) {
	Slot *s = slot(h); if (!s) return false; s->group = group;
	g_ps->GetBodyInterface().SetCollisionGroup(s->id, CollisionGroup(g_pair, group ? group : CollisionGroup::cInvalidGroup, (CollisionGroup::SubGroupID)idx_of(h))); return true;
}
bool body_wake(int h) { Slot *s = slot(h); if (!s || !s->enabled) return false; g_ps->GetBodyInterface().ActivateBody(s->id); return true; }
bool body_sleep(int h) { Slot *s = slot(h); if (!s || !s->enabled) return false; g_ps->GetBodyInterface().DeactivateBody(s->id); return true; }
bool body_set_enabled(int h, bool on) {
	Slot *s = slot(h); if (!s) return false; BodyInterface &bi = g_ps->GetBodyInterface();
	if (on && !bi.IsAdded(s->id)) bi.AddBody(s->id, EActivation::Activate);
	else if (!on && bi.IsAdded(s->id)) bi.RemoveBody(s->id);
	s->enabled = on; return true;
}
bool body_info(int h, BodyInfo &o) {
	Slot *s = slot(h); if (!s) return false;
	BodyLockRead lk(g_ps->GetBodyLockInterface(), s->id); if (!lk.Succeeded()) return false;
	const Body &b = lk.GetBody();
	const MotionProperties *mp = b.IsStatic() ? nullptr : b.GetMotionPropertiesUnchecked();
	o.mass = mp && mp->GetInverseMass() > 0 ? 1.0f / mp->GetInverseMass() : 0;
	o.friction = b.GetFriction(); o.restitution = b.GetRestitution();
	o.lin_damp = mp ? mp->GetLinearDamping() : 0; o.ang_damp = mp ? mp->GetAngularDamping() : 0; o.gravity = mp ? mp->GetGravityFactor() : 0;
	o.speed = b.GetLinearVelocity().Length() / UNIT;
	o.motion = s->motion; o.layer = s->layer; o.group = s->group;
	o.sleeping = !b.IsActive(); o.enabled = s->enabled; o.sensor = b.IsSensor();
	AABox bb = b.GetWorldSpaceBounds(); out3(bb.mMin, o.bmin); out3(bb.mMax, o.bmax);
	out3(Vec3(b.GetCenterOfMassPosition()), o.com);
	return true;
}
bool body_bounds(int h, float *mins, float *maxs) {
	Slot *s = slot(h); if (!s) return false;
	BodyLockRead lk(g_ps->GetBodyLockInterface(), s->id); if (!lk.Succeeded()) return false;
	AABox bb = lk.GetBody().GetWorldSpaceBounds(); out3(bb.mMin, mins); out3(bb.mMax, maxs); return true;
}
bool body_render(int h, float alpha, float *pos, float *ang) {
	Slot *s = slot(h); if (!s) return false;
	alpha = std::max(0.0f, std::min(1.0f, alpha));
	for (int k = 0; k < 3; k++) pos[k] = s->prev_p[k] + (s->cur_p[k] - s->prev_p[k]) * alpha;
	Quat a(s->prev_q[0], s->prev_q[1], s->prev_q[2], s->prev_q[3]), b(s->cur_q[0], s->cur_q[1], s->cur_q[2], s->cur_q[3]);
	Quat q = alpha >= 1 ? b : a.SLERP(b, alpha);
	quat_angles(q.Normalized(), ang);
	return true;
}
void set_contact_events(int h, float min_speed) { Slot *s = slot(h); if (s) s->contact_min = min_speed; }
void no_collide(int a, int b, bool on) {
	if (!slot(a) || !slot(b)) return;
	uint64_t k = pair_key((uint32_t)idx_of(a), (uint32_t)idx_of(b));
	if (on) g_nocoll.insert(k); else g_nocoll.erase(k);
}
bool body_buoyancy(int h, const float *surface, float buoyancy, float lin_drag, float ang_drag, float dt) {
	Slot *s = slot(h); if (!dyn(s)) return false;
	return g_ps->GetBodyInterface().ApplyBuoyancyImpulse(s->id, RV(surface), Vec3::sAxisZ(), buoyancy, lin_drag, ang_drag, Vec3::sZero(), g_ps->GetGravity(), dt);
}
void body_set_user(int h, int user) { Slot *s = slot(h); if (s) s->user = user; }
int body_user(int h) { Slot *s = slot(h); return s ? s->user : 0; }
bool body_set_shape(int h, const ShapeDesc &d, std::string &err) {
	Slot *s = slot(h); if (!s) { err = "invalid body"; return false; }
	RefConst<Shape> sh = make_shape(d, err); if (!sh) return false;
	if (sh->MustBeStatic() && s->motion != M_STATIC) { err = "mesh shapes can only be static"; return false; }
	g_ps->GetBodyInterface().SetShape(s->id, sh, s->motion == M_DYNAMIC, EActivation::Activate); return true;
}

bool body_add_accel(int h, const float *a, float dt) {
	Slot *s = slot(h); if (!dyn(s)) return false;
	BodyLockWrite lk(g_ps->GetBodyLockInterface(), s->id); if (!lk.Succeeded()) return false;
	Body &b = lk.GetBody(); if (!b.IsInBroadPhase()) return false;
	b.AddImpulse(V(a) * (dt / std::max(1e-6f, b.GetMotionProperties()->GetInverseMass())));
	if (!b.IsActive()) { lk.ReleaseLock(); g_ps->GetBodyInterface().ActivateBody(s->id); }
	return true;
}
bool body_com(int h, float *com, float *mass) {
	Slot *s = slot(h); if (!s) return false;
	BodyLockRead lk(g_ps->GetBodyLockInterface(), s->id); if (!lk.Succeeded()) return false;
	const Body &b = lk.GetBody();
	if (com) out3(Vec3(b.GetCenterOfMassPosition()), com);
	if (mass) { *mass = (b.IsDynamic() && b.GetMotionProperties()->GetInverseMass() > 0) ? 1.0f / b.GetMotionProperties()->GetInverseMass() : 0; }
	return true;
}
bool body_is_dynamic(int h) { Slot *s = slot(h); return dyn(s); }
bool body_active(int h) { Slot *s = slot(h); return s && s->enabled && g_ps->GetBodyInterface().IsActive(s->id); }

// ===================================================================================== joints
static Body *lockless(int h) {
	if (h == 0) return &Body::sFixedToWorld;
	Slot *s = slot(h); if (!s) return nullptr;
	return g_ps->GetBodyLockInterfaceNoLock().TryGetBody(s->id);
}
int joint_create(const JointDesc &d, std::string &err) {
	if (!g_ready) { err = "physics not initialised"; return 0; }
	if (d.a == 0 && d.b == 0) { err = "a joint needs at least one body"; return 0; }
	if (d.a == d.b) { err = "a joint needs two different bodies"; return 0; }
	Body *A = lockless(d.a), *B = lockless(d.b);
	if (!A || !B) { err = "invalid body"; return 0; }
	if (A == &Body::sFixedToWorld) std::swap(A, B);   // world must be the second body
	RVec3 p = RV(d.point);
	Vec3 axis = VR(d.axis); if (axis.LengthSq() < 1e-6f) axis = Vec3::sAxisZ(); axis = axis.Normalized();
	Vec3 norm = axis.GetNormalizedPerpendicular();
	Ref<TwoBodyConstraintSettings> cs;
	switch (d.type) {
	case J_FIXED: { auto *s = new FixedConstraintSettings(); s->mAutoDetectPoint = true; cs = s; break; }
	case J_POINT: { auto *s = new PointConstraintSettings(); s->mPoint1 = s->mPoint2 = p; cs = s; break; }
	case J_HINGE: { auto *s = new HingeConstraintSettings(); s->mPoint1 = s->mPoint2 = p; s->mHingeAxis1 = s->mHingeAxis2 = axis; s->mNormalAxis1 = s->mNormalAxis2 = norm;
		if (d.limits) { s->mLimitsMin = d.min * DEG; s->mLimitsMax = d.max * DEG; }
		if (d.spring_hz > 0) { s->mLimitsSpringSettings.mFrequency = d.spring_hz; s->mLimitsSpringSettings.mDamping = d.spring_damp; }
		s->mMaxFrictionTorque = d.friction; cs = s; break; }
	case J_SLIDER: { auto *s = new SliderConstraintSettings(); s->mAutoDetectPoint = true; s->SetSliderAxis(axis);
		if (d.limits) { s->mLimitsMin = d.min * UNIT; s->mLimitsMax = d.max * UNIT; }
		if (d.spring_hz > 0) { s->mLimitsSpringSettings.mFrequency = d.spring_hz; s->mLimitsSpringSettings.mDamping = d.spring_damp; }
		s->mMaxFrictionForce = d.friction; cs = s; break; }
	case J_DISTANCE: { auto *s = new DistanceConstraintSettings(); s->mPoint1 = p; s->mPoint2 = d.has_point2 ? RV(d.point2) : p;
		if (d.limits) { s->mMinDistance = std::max(0.0f, d.min) * UNIT; s->mMaxDistance = std::max(d.min, d.max) * UNIT; }
		if (d.spring_hz > 0) { s->mLimitsSpringSettings.mFrequency = d.spring_hz; s->mLimitsSpringSettings.mDamping = d.spring_damp; }
		cs = s; break; }
	case J_CONE: { auto *s = new ConeConstraintSettings(); s->mPoint1 = s->mPoint2 = p; s->mTwistAxis1 = s->mTwistAxis2 = axis; s->mHalfConeAngle = d.cone_angle * DEG; cs = s; break; }
	default: err = "unknown joint type"; return 0;
	}
	Ref<Constraint> c = cs->Create(*A, *B);
	if (!c) { err = "joint creation failed"; return 0; }
	int i;
	if (!g_jfree.empty()) { i = g_jfree.back(); g_jfree.pop_back(); } else { g_joints.push_back(JSlot()); i = (int)g_joints.size() - 1; }
	JSlot &js = g_joints[i]; js.c = c; js.used = true; js.type = d.type; js.a = d.a; js.b = d.b; js.break_force = d.break_force; js.vehicle = false; js.user = 0;
	g_ps->AddConstraint(c);
	if (!d.collide && d.a && d.b) no_collide(d.a, d.b, true);
	if (d.a) body_wake(d.a); if (d.b) body_wake(d.b);
	return ((int)js.gen << 16) | i;
}
bool joint_valid(int j) { return jslot(j) != nullptr; }
void joint_remove(int j) {
	JSlot *js = jslot(j); if (!js) return;
	if (js->vehicle) g_ps->RemoveStepListener(static_cast<VehicleConstraint *>(js->c.GetPtr()));
	g_ps->RemoveConstraint(js->c);
	if (js->a && js->b) {   // keep a no_collide that another joint still needs
		bool other = false;
		for (size_t k = 1; k < g_joints.size(); k++) { JSlot &o = g_joints[k]; if (&o != js && o.used && ((o.a == js->a && o.b == js->b) || (o.a == js->b && o.b == js->a))) other = true; }
		if (!other) no_collide(js->a, js->b, false);
	}
	if (js->a) body_wake(js->a); if (js->b) body_wake(js->b);
	js->c = nullptr; js->used = false; js->gen = (uint16_t)(js->gen + 1 ? js->gen + 1 : 1);
	g_jfree.push_back(idx_of(j));
}
bool joint_motor(int j, int mode, float target, float max_force, std::string &err) {
	JSlot *js = jslot(j); if (!js) { err = "invalid joint"; return false; }
	EMotorState st = mode == 1 ? EMotorState::Velocity : mode == 2 ? EMotorState::Position : EMotorState::Off;
	if (js->type == J_HINGE) {
		auto *h = static_cast<HingeConstraint *>(js->c.GetPtr());
		if (max_force > 0) { h->GetMotorSettings().SetTorqueLimit(max_force); }
		h->SetMotorState(st);
		if (mode == 1) h->SetTargetAngularVelocity(target * DEG); else if (mode == 2) h->SetTargetAngle(target * DEG);
	} else if (js->type == J_SLIDER) {
		auto *s = static_cast<SliderConstraint *>(js->c.GetPtr());
		if (max_force > 0) { s->GetMotorSettings().SetForceLimit(max_force); }
		s->SetMotorState(st);
		if (mode == 1) s->SetTargetVelocity(target * UNIT); else if (mode == 2) s->SetTargetPosition(target * UNIT);
	} else { err = "only hinge and slider joints have motors"; return false; }
	if (js->a) body_wake(js->a); if (js->b) body_wake(js->b);
	return true;
}
bool joint_set_limits(int j, float mn, float mx, std::string &err) {
	JSlot *js = jslot(j); if (!js) { err = "invalid joint"; return false; }
	if (js->type == J_HINGE) static_cast<HingeConstraint *>(js->c.GetPtr())->SetLimits(mn * DEG, mx * DEG);
	else if (js->type == J_SLIDER) static_cast<SliderConstraint *>(js->c.GetPtr())->SetLimits(mn * UNIT, mx * UNIT);
	else if (js->type == J_DISTANCE) static_cast<DistanceConstraint *>(js->c.GetPtr())->SetDistance(std::max(0.0f, mn) * UNIT, std::max(mn, mx) * UNIT);
	else { err = "this joint has no limits"; return false; }
	if (js->a) body_wake(js->a); if (js->b) body_wake(js->b);
	return true;
}
static float joint_force(JSlot &js, float dt) {   // newtons (approx) of the position part
	if (dt <= 0) return 0;
	Constraint *c = js.c.GetPtr(); float l = 0;
	switch (js.type) {
	case J_FIXED: l = static_cast<FixedConstraint *>(c)->GetTotalLambdaPosition().Length(); break;
	case J_POINT: l = static_cast<PointConstraint *>(c)->GetTotalLambdaPosition().Length(); break;
	case J_HINGE: l = static_cast<HingeConstraint *>(c)->GetTotalLambdaPosition().Length(); break;
	case J_SLIDER: { auto v = static_cast<SliderConstraint *>(c)->GetTotalLambdaPosition(); l = sqrtf(v[0] * v[0] + v[1] * v[1]); break; }
	case J_DISTANCE: l = fabsf(static_cast<DistanceConstraint *>(c)->GetTotalLambdaPosition()); break;
	case J_CONE: l = static_cast<ConeConstraint *>(c)->GetTotalLambdaPosition().Length(); break;
	}
	return l / dt;
}
bool joint_info(int j, JointInfo &o) {
	JSlot *js = jslot(j); if (!js) return false;
	o.type = js->vehicle ? -1 : js->type; o.a = js->a; o.b = js->b; o.enabled = js->c->GetEnabled(); o.value = 0;
	o.force = js->vehicle ? 0 : joint_force(*js, g_last_dt);
	if (js->type == J_HINGE && !js->vehicle) o.value = static_cast<HingeConstraint *>(js->c.GetPtr())->GetCurrentAngle() / DEG;
	else if (js->type == J_SLIDER && !js->vehicle) o.value = static_cast<SliderConstraint *>(js->c.GetPtr())->GetCurrentPosition() / UNIT;
	return true;
}
void joint_list(std::vector<int> &out) { out.clear(); for (size_t i = 1; i < g_joints.size(); i++) if (g_joints[i].used) out.push_back(((int)g_joints[i].gen << 16) | (int)i); }
void joint_set_user(int j, int user) { JSlot *js = jslot(j); if (js) js->user = user; }

// ===================================================================================== vehicles
int vehicle_create(const VehicleDesc &d, std::string &err) {
	Slot *s = slot(d.body); if (!s) { err = "invalid vehicle body"; return 0; }
	if (s->motion != M_DYNAMIC) { err = "the vehicle body must be dynamic"; return 0; }
	if (d.wheels.size() < 2 || d.wheels.size() > 8) { err = "a vehicle needs 2..8 wheels"; return 0; }
	Body *B = g_ps->GetBodyLockInterfaceNoLock().TryGetBody(s->id); if (!B) { err = "invalid vehicle body"; return 0; }
	VehicleConstraintSettings vs;
	vs.mUp = Vec3::sAxisZ(); vs.mForward = Vec3::sAxisX();
	vs.mMaxPitchRollAngle = std::max(1.0f, std::min(180.0f, d.max_pitch_roll)) * DEG;
	for (const WheelDesc &w : d.wheels) {
		auto *ws = new WheelSettingsWV();
		ws->mPosition = V(w.pos);
		ws->mSuspensionDirection = Vec3(0, 0, -1); ws->mSteeringAxis = Vec3(0, 0, 1); ws->mWheelUp = Vec3(0, 0, 1); ws->mWheelForward = Vec3(1, 0, 0);
		ws->mSuspensionMinLength = std::max(0.0f, w.susp_min) * UNIT; ws->mSuspensionMaxLength = std::max(w.susp_min + 0.5f, w.susp_max) * UNIT;
		ws->mSuspensionSpring.mFrequency = w.susp_hz; ws->mSuspensionSpring.mDamping = w.susp_damp;
		ws->mRadius = std::max(1.0f, w.radius) * UNIT; ws->mWidth = std::max(0.5f, w.width) * UNIT;
		ws->mMaxSteerAngle = w.steer ? w.max_steer * DEG : 0.0f;
		ws->mMaxBrakeTorque = d.max_brake; ws->mMaxHandBrakeTorque = w.handbrake ? d.max_handbrake : 0.0f;
		vs.mWheels.push_back(ws);
	}
	auto *ctl = new WheeledVehicleControllerSettings();
	ctl->mEngine.mMaxTorque = d.engine_torque; ctl->mEngine.mMaxRPM = d.max_rpm; ctl->mEngine.mMinRPM = d.min_rpm;
	// differentials: pair driven wheels in order (0,1) (2,3) ...
	std::vector<int> driven; for (size_t i = 0; i < d.wheels.size(); i++) if (d.wheels[i].drive) driven.push_back((int)i);
	if (driven.empty()) for (size_t i = 0; i < d.wheels.size(); i++) driven.push_back((int)i);
	for (size_t i = 0; i < driven.size(); i += 2) {
		VehicleDifferentialSettings df; df.mLeftWheel = driven[i]; df.mRightWheel = i + 1 < driven.size() ? driven[i + 1] : -1;
		ctl->mDifferentials.push_back(df);
	}
	float ratio = 1.0f / (float)ctl->mDifferentials.size(); for (auto &df : ctl->mDifferentials) df.mEngineTorqueRatio = ratio;
	if (d.gears >= 1 && d.gears <= 8 && d.gears != 5) { ctl->mTransmission.mGearRatios.clear(); for (int g = 0; g < d.gears; g++) ctl->mTransmission.mGearRatios.push_back(2.66f * powf(0.75f, (float)g)); }
	vs.mController = ctl;
	Ref<VehicleConstraint> vc = new VehicleConstraint(*B, vs);
	vc->SetVehicleCollisionTester(new VehicleCollisionTesterCastCylinder(L_MOVING));
	static_cast<WheeledVehicleController *>(vc->GetController())->SetTireMaxImpulseCallback(
		[](uint, float &lon, float &lat, float susp, float lonf, float latf, float, float, float) { lon = 10.0f * lonf * susp; lat = latf * susp; });
	int i;
	if (!g_jfree.empty()) { i = g_jfree.back(); g_jfree.pop_back(); } else { g_joints.push_back(JSlot()); i = (int)g_joints.size() - 1; }
	JSlot &js = g_joints[i]; js.c = vc; js.used = true; js.type = -1; js.a = d.body; js.b = 0; js.break_force = 0; js.vehicle = true; js.user = 0;
	g_ps->AddConstraint(vc); g_ps->AddStepListener(vc);
	return ((int)js.gen << 16) | i;
}
bool is_vehicle(int j) { JSlot *js = jslot(j); return js && js->vehicle; }
bool vehicle_input(int v, float fwd, float right, float brake, float hb) {
	JSlot *js = jslot(v); if (!js || !js->vehicle) return false;
	auto *vc = static_cast<VehicleConstraint *>(js->c.GetPtr());
	auto *ctl = static_cast<WheeledVehicleController *>(vc->GetController());
	auto cl = [](float x, float a, float b) { return std::max(a, std::min(b, x)); };
	ctl->SetDriverInput(cl(fwd, -1, 1), cl(right, -1, 1), cl(brake, 0, 1), cl(hb, 0, 1));
	if (fwd != 0 || right != 0 || brake != 0 || hb != 0) body_wake(js->a);
	return true;
}
bool vehicle_info(int v, float &speed, float &rpm, int &gear, std::vector<WheelInfo> &wheels) {
	JSlot *js = jslot(v); if (!js || !js->vehicle) return false;
	auto *vc = static_cast<VehicleConstraint *>(js->c.GetPtr());
	auto *ctl = static_cast<WheeledVehicleController *>(vc->GetController());
	Slot *s = slot(js->a); if (!s) return false;
	BodyInterface &bi = g_ps->GetBodyInterface();
	Vec3 vel = bi.GetLinearVelocity(s->id); Quat q = bi.GetRotation(s->id);
	speed = vel.Dot(q * Vec3::sAxisX()) / UNIT;
	rpm = ctl->GetEngine().GetCurrentRPM(); gear = ctl->GetTransmission().GetCurrentGear();
	wheels.clear();
	for (uint w = 0; w < (uint)vc->GetWheels().size(); w++) {
		WheelInfo wi; RMat44 m = vc->GetWheelWorldTransform(w, Vec3::sAxisY(), Vec3::sAxisZ());
		out3(Vec3(m.GetTranslation()), wi.pos); quat_angles(m.GetQuaternion().Normalized(), wi.ang);
		const Wheel *wh = vc->GetWheel(w); wi.contact = wh->HasContact(); wi.rpm = wh->GetAngularVelocity() * 9.5492966f;
		wheels.push_back(wi);
	}
	return true;
}

// ===================================================================================== queries
class LayerSel final : public ObjectLayerFilter {
public:
	bool world, bodies, sensors;
	LayerSel(bool w, bool b, bool s) : world(w), bodies(b), sensors(s) {}
	bool ShouldCollide(ObjectLayer l) const override {
		if (l == L_WORLD || l == L_KWORLD) return world;
		if (l == L_SENSOR) return sensors;
		if (l == L_PLAYER) return false;
		return bodies;
	}
};
static void fill_hit(const BodyID &id, RVec3Arg p, const SubShapeID &sub, Hit &h) {
	h.body = handle_of_body(id);
	out3(Vec3(p), h.pos);
	BodyLockRead lk(g_ps->GetBodyLockInterface(), id);
	if (lk.Succeeded()) { Vec3 n = lk.GetBody().GetWorldSpaceSurfaceNormal(sub, p); h.normal[0] = n.GetX(); h.normal[1] = n.GetY(); h.normal[2] = n.GetZ(); }
	else { h.normal[0] = h.normal[1] = 0; h.normal[2] = 1; }
}
bool raycast(const float *from, const float *to, int ignore_body, bool world, bool bodies, bool sensors, Hit &h) {
	h.body = -1; h.fraction = 1; if (!g_ready) return false;
	RRayCast ray(RV(from), V(to) - V(from));
	RayCastResult r;
	LayerSel ls(world, bodies, sensors);
	Slot *ig = slot(ignore_body);
	IgnoreSingleBodyFilter ibf(ig ? ig->id : BodyID());
	BodyFilter none;
	if (!g_ps->GetNarrowPhaseQuery().CastRay(ray, r, {}, ls, ig ? (const BodyFilter &)ibf : none)) return false;
	h.fraction = r.mFraction;
	fill_hit(r.mBodyID, ray.GetPointOnRay(r.mFraction), r.mSubShapeID2, h);
	return true;
}
bool sweep_sphere(const float *from, const float *to, float radius, int ignore_body, bool world, Hit &h) {
	h.body = -1; h.fraction = 1; if (!g_ready) return false;
	SphereShape sphere(std::max(0.5f, radius) * UNIT); sphere.SetEmbedded();
	RShapeCast sc(&sphere, Vec3::sOne(), RMat44::sTranslation(RV(from)), V(to) - V(from));
	ShapeCastSettings ss; ss.mBackFaceModeTriangles = EBackFaceMode::CollideWithBackFaces;
	ClosestHitCollisionCollector<CastShapeCollector> col;
	LayerSel ls(world, true, false);
	Slot *ig = slot(ignore_body);
	IgnoreSingleBodyFilter ibf(ig ? ig->id : BodyID()); BodyFilter none;
	g_ps->GetNarrowPhaseQuery().CastShape(sc, ss, RVec3::sZero(), col, {}, ls, ig ? (const BodyFilter &)ibf : none);
	if (!col.HadHit()) return false;
	h.fraction = col.mHit.mFraction;
	h.body = handle_of_body(col.mHit.mBodyID2);
	out3(Vec3(col.mHit.mContactPointOn2), h.pos);
	Vec3 n = -col.mHit.mPenetrationAxis.NormalizedOr(Vec3::sAxisZ()); h.normal[0] = n.GetX(); h.normal[1] = n.GetY(); h.normal[2] = n.GetZ();
	return true;
}
static void overlap(const Shape *shape, RMat44Arg xf, std::vector<int> &out, bool sensors) {
	out.clear(); if (!g_ready) return;
	CollideShapeSettings cs;
	AllHitCollisionCollector<CollideShapeCollector> col;
	LayerSel ls(false, true, sensors);
	g_ps->GetNarrowPhaseQuery().CollideShape(shape, Vec3::sOne(), xf, cs, RVec3::sZero(), col, {}, ls);
	std::set<int> seen;
	for (auto &hit : col.mHits) { int h = handle_of_body(hit.mBodyID2); if (h && seen.insert(h).second) out.push_back(h); }
}
void overlap_sphere(const float *c, float r, std::vector<int> &out, bool sensors) {
	SphereShape s(std::max(0.5f, r) * UNIT); s.SetEmbedded(); overlap(&s, RMat44::sTranslation(RV(c)), out, sensors);
}
void overlap_box(const float *c, const float *half, const float *ang, std::vector<int> &out, bool sensors) {
	Vec3 h(std::max(0.5f, half[0]) * UNIT, std::max(0.5f, half[1]) * UNIT, std::max(0.5f, half[2]) * UNIT);
	BoxShape b(h, 0); b.SetEmbedded();
	overlap(&b, RMat44::sRotationTranslation(ang ? angles_quat(ang) : Quat::sIdentity(), RV(c)), out, sensors);
}

// ===================================================================================== stepping
static std::vector<int> g_broken;
void step(float dt, int collision_steps) {
	if (!g_ready || dt <= 0) return;
	auto t0 = std::chrono::steady_clock::now();
	BodyInterface &bi = g_ps->GetBodyInterface();
	// kinematic targets set since the last step
	for (size_t i = 1; i < g_slots.size(); i++) {
		Slot &s = g_slots[i]; if (!s.used || !s.kin_pending) continue;
		s.kin_pending = false;
		if (!s.enabled) continue;
		bi.MoveKinematic(s.id, RVec3(s.kin_pos[0], s.kin_pos[1], s.kin_pos[2]), Quat(s.kin_q[0], s.kin_q[1], s.kin_q[2], s.kin_q[3]).Normalized(), dt);
	}
	g_ps->Update(dt, std::max(1, std::min(4, collision_steps)), g_temp, g_jobs);
	g_last_dt = dt;
	// interpolation snapshots
	BodyIDVector act; g_ps->GetActiveBodies(EBodyType::RigidBody, act);
	static std::vector<uint8_t> moved; moved.assign(g_slots.size(), 0);
	for (const BodyID &id : act) { uint32_t k = id.GetIndex(); int i = k < g_by_jolt.size() ? g_by_jolt[k] : 0; if (i) { snapshot_id(g_slots[i], false); moved[i] = 1; } }
	for (size_t i = 1; i < g_slots.size(); i++) { Slot &s = g_slots[i]; if (s.used && !moved[i]) { memcpy(s.prev_p, s.cur_p, sizeof s.cur_p); memcpy(s.prev_q, s.cur_q, sizeof s.cur_q); } }
	// breakable joints
	for (size_t j = 1; j < g_joints.size(); j++) {
		JSlot &js = g_joints[j]; if (!js.used || js.vehicle || js.break_force <= 0 || !js.c->GetEnabled()) continue;
		if (joint_force(js, dt) > js.break_force) { js.c->SetEnabled(false); g_broken.push_back(((int)js.gen << 16) | (int)j); }
	}
	double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
	g_stats.steps++; g_stats.step_ms = g_stats.step_ms * 0.95f + (float)ms * 0.05f; if ((float)ms > g_stats.step_ms_max) g_stats.step_ms_max = (float)ms;
}
void events(std::vector<ContactEv> &c, std::vector<TriggerEv> &t, std::vector<int> &broken) {
	{ std::lock_guard<std::mutex> lk(g_evm); c.swap(g_contacts); t.swap(g_triggers); g_contacts.clear(); g_triggers.clear(); }
	broken.swap(g_broken); g_broken.clear();
}
Stats stats() {
	Stats s = g_stats; s.bodies = body_count(); s.world_tris = g_world_tris; s.joints = 0;
	for (size_t i = 1; i < g_joints.size(); i++) s.joints += g_joints[i].used;
	s.active = g_ready ? (int)g_ps->GetNumActiveBodies(EBodyType::RigidBody) : 0;
	return s;
}
void reset_stats() { g_stats = Stats{}; }
}
