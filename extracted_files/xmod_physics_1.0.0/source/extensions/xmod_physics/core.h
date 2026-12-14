// core.h - the physics world (Jolt Physics) behind a small C++ interface.
// This header includes NEITHER Jolt NOR the HLSDK (their macros clash: HLSDK defines min/max), so:
//   core*.cpp  include Jolt  + this header      (no engine code)
//   the rest   include HLSDK + this header      (no Jolt)
// Everything at this interface is in GAME UNITS (1 unit = 1 inch = 0.0254 m), seconds, kilograms and degrees.
// Angles are GoldSrc "AngleVectors" angles: pitch (positive = nose down), yaw, roll.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace pc {

const float UNIT = 0.0254f;          // meters per game unit

enum Motion { M_STATIC = 0, M_KINEMATIC = 1, M_DYNAMIC = 2 };
// object layers
enum Layer { L_WORLD = 0, L_MOVING = 1, L_DEBRIS = 2, L_PLAYER = 3, L_SENSOR = 4, L_KWORLD = 5, L_NOPLAYER = 6, L_COUNT = 7 };
enum ShapeType { S_BOX, S_SPHERE, S_CAPSULE, S_CYLINDER, S_HULL, S_COMPOUND, S_MESH };

struct ShapeDesc {
	ShapeType type = S_BOX;
	float half[3] = {8, 8, 8};       // box half extents
	float radius = 8;                // sphere / capsule / cylinder
	float height = 16;               // capsule / cylinder: full height of the cylinder part (capsule) or whole cylinder, along Z
	float offset[3] = {0, 0, 0};     // shape position in body space
	float angles[3] = {0, 0, 0};     // shape rotation in body space
	std::vector<float> points;       // hull points / mesh vertices (xyz ...)
	std::vector<int> tris;           // mesh triangles (static/kinematic only)
	std::vector<ShapeDesc> parts;    // compound
	float convex_radius = -1;        // <0 = default
};

struct BodyDesc {
	ShapeDesc shape;
	float pos[3] = {0, 0, 0};
	float ang[3] = {0, 0, 0};
	float vel[3] = {0, 0, 0};
	float avel[3] = {0, 0, 0};       // degrees/s around world X Y Z
	int motion = M_DYNAMIC;
	int layer = L_MOVING;
	float mass = 0;                  // >0 overrides density
	float density = 400;             // kg/m^3
	float friction = 0.6f;
	float restitution = 0.15f;
	float lin_damp = 0.05f;
	float ang_damp = 0.1f;
	float gravity = 1;               // gravity factor
	bool ccd = true;                 // linear cast (no tunnelling through thin walls)
	bool sensor = false;
	bool allow_sleep = true;
	bool active = true;
	uint32_t group = 0;              // bodies with the same non-zero group never collide
	float max_speed = 4000;          // units/s
};

struct Hit {                         // raycast / sweep result
	int body = 0;                    // 0 = world (static mesh) ; -1 = nothing
	float pos[3], normal[3];
	float fraction = 1;
	int sub = 0;                     // world: brush model index (0 = worldspawn) for static mesh hits
};

struct ContactEv { int a, b; float pos[3], normal[3]; float speed; bool added; };
struct TriggerEv { int sensor, other; bool enter; };

// ---------------------------------------------------------------------------------- lifecycle
bool init(int threads, int max_bodies, std::string &err);
void shutdown();
bool ready();
void clear();                        // remove every body / joint (map change)
void set_gravity(float x, float y, float z);
void get_gravity(float *g);

// static world: triangle soup in game units. `tag` per triangle (brush model index) is returned in Hit::sub.
// Call once per map (replaces the previous world mesh). Returns triangle count actually used.
int set_world(const std::vector<float> &verts, const std::vector<int> &tris, const std::vector<int> &tags, std::string &err);
bool has_world();

// ---------------------------------------------------------------------------------- bodies
int  body_create(const BodyDesc &d, std::string &err);   // returns handle > 0 or 0
bool body_valid(int h);
void body_remove(int h);
int  body_count();
void body_list(std::vector<int> &out);
bool body_get(int h, float *pos, float *ang, float *vel, float *avel);      // any pointer may be null
bool body_set_transform(int h, const float *pos, const float *ang, bool wake);  // teleport (pos/ang may be null)
bool body_set_velocity(int h, const float *vel, const float *avel);
bool body_move_kinematic(int h, const float *pos, const float *ang, float dt);
bool body_impulse(int h, const float *imp, const float *at);    // at = world point or null (center of mass)
bool body_angular_impulse(int h, const float *imp);
bool body_add_force(int h, const float *f, const float *at);    // for this step
bool body_add_torque(int h, const float *t);
bool body_set_props(int h, const char *key, float v, std::string &err);   // friction restitution lin_damp ang_damp gravity mass max_speed
bool body_set_motion(int h, int motion, std::string &err);
bool body_set_layer(int h, int layer);
bool body_set_group(int h, uint32_t group);
bool body_wake(int h);
bool body_sleep(int h);
bool body_set_enabled(int h, bool on);     // in/out of the simulation (keeps the body)
struct BodyInfo { float mass, friction, restitution, lin_damp, ang_damp, gravity, speed; int motion, layer; bool sleeping, enabled, sensor; float bmin[3], bmax[3]; float com[3]; uint32_t group; };
bool body_info(int h, BodyInfo &bi);
bool body_bounds(int h, float *mins, float *maxs);     // world AABB (game units)
// interpolation for display: state before / after the last step
bool body_render(int h, float alpha, float *pos, float *ang);
void set_contact_events(int h, float min_speed);       // <0 = off
void no_collide(int a, int b, bool on);
bool body_buoyancy(int h, const float *surface, float buoyancy, float lin_drag, float ang_drag, float dt);  // between steps
void body_set_user(int h, int user);   // engine side data (edict index)
int  body_user(int h);
bool body_set_shape(int h, const ShapeDesc &s, std::string &err);
bool body_add_accel(int h, const float *accel, float dt);   // velocity change of accel*dt, mass independent (dynamic only)
bool body_com(int h, float *com, float *mass);              // center of mass (world) + mass (0 = static/kinematic)
bool body_is_dynamic(int h);
bool body_active(int h);                                    // simulated and awake

// ---------------------------------------------------------------------------------- joints
enum JointType { J_FIXED, J_POINT, J_HINGE, J_SLIDER, J_DISTANCE, J_CONE };
struct JointDesc {
	int type = J_POINT;
	int a = 0, b = 0;                // body handles; 0 = the world
	float point[3] = {0, 0, 0};      // world anchor (A)
	float point2[3] = {0, 0, 0};     // distance joint: anchor on B
	bool has_point2 = false;
	float axis[3] = {0, 0, 1};       // hinge axis / slider axis / cone twist axis
	float min = 0, max = 0;          // limits: hinge degrees, slider units, distance units ; min > max = no limit
	bool limits = false;
	float spring_hz = 0, spring_damp = 0;   // soft limits (distance joint = spring rope)
	float cone_angle = 45;
	float friction = 0;              // hinge/slider friction (torque / force)
	bool collide = false;            // connected bodies collide with each other
	float break_force = 0;           // >0: joint breaks when the constraint force exceeds this (newtons-ish)
};
int  joint_create(const JointDesc &d, std::string &err);
bool joint_valid(int j);
void joint_remove(int j);
// motor: mode 0 off, 1 velocity (deg/s or units/s), 2 position (deg or units); max = max torque/force
bool joint_motor(int j, int mode, float target, float max_force, std::string &err);
bool joint_set_limits(int j, float min, float max, std::string &err);
struct JointInfo { int type, a, b; float value, force; bool enabled; };
bool joint_info(int j, JointInfo &ji);
void joint_list(std::vector<int> &out);
void joint_set_user(int j, int user);

// ---------------------------------------------------------------------------------- vehicles (Jolt wheeled vehicle)
struct WheelDesc { float pos[3]; float radius = 14, width = 8; float susp_min = 4, susp_max = 12, susp_hz = 1.5f, susp_damp = 0.5f; bool steer = false, drive = true, handbrake = false; float max_steer = 30; };
struct VehicleDesc { int body = 0; std::vector<WheelDesc> wheels; float engine_torque = 500, max_rpm = 6000, min_rpm = 1000; float max_brake = 1500, max_handbrake = 4000; int gears = 5; bool four_wd = false; float max_pitch_roll = 60; };
int  vehicle_create(const VehicleDesc &d, std::string &err);   // handle shared with joints table (it IS a constraint)
bool vehicle_input(int v, float forward, float right, float brake, float handbrake);
struct WheelInfo { float pos[3], ang[3]; bool contact; float rpm; };
bool vehicle_info(int v, float &speed, float &rpm, int &gear, std::vector<WheelInfo> &wheels);
bool is_vehicle(int j);

// ---------------------------------------------------------------------------------- queries
bool raycast(const float *from, const float *to, int ignore_body, bool world, bool bodies, bool sensors, Hit &h);
bool sweep_sphere(const float *from, const float *to, float radius, int ignore_body, bool world, Hit &h);
void overlap_sphere(const float *c, float r, std::vector<int> &out, bool sensors);
void overlap_box(const float *c, const float *half, const float *ang, std::vector<int> &out, bool sensors);

// ---------------------------------------------------------------------------------- simulation
// step the world by dt seconds (one Jolt update); call between frames, main thread.
void step(float dt, int collision_steps);
void events(std::vector<ContactEv> &contacts, std::vector<TriggerEv> &triggers, std::vector<int> &broken_joints);
struct Stats { int bodies, active, joints, world_tris; float step_ms, step_ms_max; int steps; };
Stats stats();
void reset_stats();

// angle helpers (shared with the engine side)
void angles_to_quat(const float *ang, float *q);   // q = x y z w
void quat_to_angles(const float *q, float *ang);
void rotate(const float *ang, const float *v, float *out);   // rotate v by angles (body -> world)
}
