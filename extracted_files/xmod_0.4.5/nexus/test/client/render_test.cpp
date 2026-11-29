// Client core test (native build): the real nexus_client.cpp + renderer run against a fake engine and an off-screen OpenGL (OSMesa).
// Replays the message stream recorded by the server test, renders PNG snapshots and checks behaviour.
// usage: render_test <stream.bin> <asset dir (acts as the game dir)> <out dir>        NOGL=1 -> test the engine-drawing fallback instead
#include "nx_sdk.h"
#include "ref_params.h"
#include "nx_client.h"
#include "nx_platform.h"
#include "../../shared/nexus_proto.h"
#include "../../shared/nexus_codec.h"
#include "net_api.h"
#include <chrono>
#include <GL/gl.h>
#include <GL/osmesa.h>
#include <dlfcn.h>
#include <cmath>
#include <algorithm>
#include <cstdarg>
#include <map>
#include <string>
#include <vector>
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

static const int W = 1280, H = 720;
static cl_enginefunc_t E; static triangleapi_t TRI; static event_api_t EV;
static std::vector<std::string> g_srv, g_cl, g_snd, g_con; static std::map<std::string, cvar_t *> g_cvars; static std::map<std::string, void (*)()> g_cmds;
static pfnUserMsgHook g_hook; static std::string g_assets; static double g_clock = 100.0; static float g_angles[3] = {0, 0, 0};
static cl_entity_t g_ents[8]; static char g_model_buf[512] = "models/player/urban/urban.mdl"; static struct model_s *g_fake_model = (struct model_s *)g_model_buf; static int g_fill = 0, g_constr = 0;
static int pass = 0, fail = 0; static std::string g_opened;
static efx_api_t EFX; static std::vector<std::string> g_fx; static dlight_t g_dl[8]; static int g_dl_keys[8], g_ndl = 0;
static dlight_t *alloc_dlight(int key) { for (int i = 0; i < g_ndl; i++) if (g_dl_keys[i] == key) return &g_dl[i]; if (g_ndl >= 8) return nullptr; g_dl_keys[g_ndl] = key; memset(&g_dl[g_ndl], 0, sizeof g_dl[0]); return &g_dl[g_ndl++]; }
static void world_camera() {                     // the engine's world matrices: eye at (0,0,17), looking along +x, z up, 90 degree fov
	glMatrixMode(GL_PROJECTION); glLoadIdentity(); float t = 4.0f * H / W; glFrustum(-4, 4, -t, t, 4, 8192);
	glMatrixMode(GL_MODELVIEW); glLoadIdentity(); glRotatef(-90, 1, 0, 0); glRotatef(90, 0, 0, 1); glTranslatef(0, 0, -17);
	glClear(GL_DEPTH_BUFFER_BIT); glEnable(GL_DEPTH_TEST); glDepthMask(1);
	glColor4f(0.35f, 0.33f, 0.3f, 1); glBegin(GL_QUADS); glVertex3f(260, -140, -40); glVertex3f(260, -260, -40); glVertex3f(260, -260, 120); glVertex3f(260, -140, 120); glEnd();   // a wall in front of the x-ray circle
	glDisable(GL_DEPTH_TEST);
}
static void ok(bool c, const std::string &what) { if (c) pass++; else { fail++; printf("CLIENT FAIL %s\n", what.c_str()); } }
static bool has(const std::vector<std::string> &v, const std::string &s) { for (auto &x : v) if (x == s) return true; return false; }
static bool has_prefix(const std::vector<std::string> &v, const std::string &s) { for (auto &x : v) if (!x.compare(0, s.size(), s)) return true; return false; }
static bool has_sub(const std::vector<std::string> &v, const std::string &s) { for (auto &x : v) if (x.find(s) != std::string::npos) return true; return false; }
static std::string unhex(const std::string &h) { std::string o; for (size_t i = 0; i + 1 < h.size(); i += 2) o += (char)strtol(h.substr(i, 2).c_str(), nullptr, 16); return o; }
static void dumpv(nxcodec::R &r, std::string &o) {
	int t = r.u8();
	switch (t) { case 0: o += "nil"; break; case 1: o += "false"; break; case 2: o += "true"; break; case 3: o += std::to_string((int32_t)r.u32()); break; case 7: o += std::to_string((long long)r.i64()); break;
		case 4: { char b[40]; snprintf(b, sizeof b, "%g", r.f64()); o += b; break; }
		case 5: { unsigned n = r.u16(); const char *b; if (r.bytes(n, &b)) o.append(b, n); break; }
		case 6: { unsigned n = r.u16(); o += "{"; for (unsigned i = 0; i < n && r.ok; i++) { dumpv(r, o); o += "="; dumpv(r, o); o += ","; } o += "}"; break; }
		default: r.ok = false; }
}
// client -> server messages (nexus_lm pieces) seen so far: name -> printable value
static std::vector<std::pair<std::string, std::string>> up_msgs(const std::vector<std::string> &srv) {
	std::vector<std::pair<std::string, std::string>> out; std::string cur;
	for (auto &c : srv) { if (c.compare(0, 9, "nexus_lm ")) continue; int fl = atoi(c.c_str() + 9); size_t sp = c.find(' ', 9); if (sp == std::string::npos) continue;
		if (fl & 1) cur.clear(); cur += unhex(c.substr(sp + 1));
		if (fl & 2) { size_t nl = (unsigned char)cur[0]; std::string name = cur.substr(1, nl); nxcodec::R r{(const unsigned char *)cur.data() + 1 + nl, (const unsigned char *)cur.data() + cur.size()}; std::string v; dumpv(r, v); out.emplace_back(name, v); } }
	return out;
}
static std::string up_find(const std::vector<std::string> &srv, const std::string &name) { for (auto &m : up_msgs(srv)) if (m.first == name) return m.second; return "(none)"; }
static int elements() { g_con.clear(); g_cmds["nexus_info"](); for (auto &l : g_con) { size_t p = l.find("elements: "); if (p != std::string::npos) return atoi(l.c_str() + p + 10); } return -1; }

static void con_printf(char *fmt, ...) { char b[1024]; va_list a; va_start(a, fmt); vsnprintf(b, sizeof b, fmt, a); va_end(a); g_con.push_back(b); if (getenv("NXCON") && strstr(b, "nexus lua")) printf("CON %s", b); }
static int w2s(float *w, float *s) {                                      // camera at (0,0,17) looking along +x, 90 degree horizontal fov
	float f = w[0], r = -w[1], u = w[2] - 17; if (f <= 1) return 1;
	s[0] = r / f; s[1] = u / f * ((float)W / H); return 0;
}
static void trace(float *, float *end, int, int, pmtrace_s *tr) { memset(tr, 0, sizeof *tr); tr->fraction = end[1] < -140 ? 0.5f : 1.0f; }   // a wall hides everything at y < -140
static void fake_createmove(float, usercmd_s *, int) { float a[3]; E.GetViewAngles(a); a[1] -= 10; a[0] += 5; E.SetViewAngles(a); }          // "mouse moved right and down"

static void scene() {                                                    // something game-like behind the overlay
	glViewport(0, 0, W, H); glMatrixMode(GL_PROJECTION); glLoadIdentity(); glOrtho(0, W, H, 0, -1, 1); glMatrixMode(GL_MODELVIEW); glLoadIdentity();
	glDisable(GL_TEXTURE_2D); glDisable(GL_BLEND);
	glBegin(GL_QUADS); glColor3f(0.36f, 0.52f, 0.72f); glVertex2f(0, 0); glVertex2f(W, 0); glColor3f(0.75f, 0.80f, 0.85f); glVertex2f(W, H * 0.5f); glVertex2f(0, H * 0.5f);
	glColor3f(0.48f, 0.42f, 0.32f); glVertex2f(0, H * 0.5f); glVertex2f(W, H * 0.5f); glColor3f(0.30f, 0.26f, 0.20f); glVertex2f(W, H); glVertex2f(0, H);
	glColor3f(0.42f, 0.36f, 0.30f); glVertex2f(820, 250); glVertex2f(1100, 250); glVertex2f(1100, 470); glVertex2f(820, 470); glEnd();
}
static void snapshot(unsigned char *buf, const std::string &path) { glFinish(); stbi_write_png(path.c_str(), W, H, 4, buf, W * 4); }

int main(int argc, char **argv) {
	setvbuf(stdout, NULL, _IONBF, 0); if (argc < 4) { printf("usage: render_test stream.bin assets outdir\n"); return 2; }
	g_assets = argv[2]; std::string out = argv[3]; bool nogl = getenv("NOGL") != nullptr;
	std::vector<unsigned char> fb((size_t)W * H * 4); OSMesaContext ctx = nullptr;
	if (!nogl) { ctx = OSMesaCreateContextExt(OSMESA_RGBA, 16, 0, 0, nullptr); if (!ctx || !OSMesaMakeCurrent(ctx, fb.data(), GL_UNSIGNED_BYTE, W, H)) { printf("no OSMesa context\n"); return 2; } OSMesaPixelStore(OSMESA_Y_UP, 0);
		nxp::gl_override = [](const char *n) -> void * { return dlsym(RTLD_DEFAULT, n); }; }
	else nxp::gl_override = [](const char *) -> void * { return nullptr; };
	nxp::clock_override = []() { return g_clock; };
	nxp::url_override = [](const std::string &u) { g_opened = u; return true; };
	memset(&E, 0, sizeof E); memset(&TRI, 0, sizeof TRI); memset(&EV, 0, sizeof EV);
	E.Con_Printf = con_printf;
	E.pfnRegisterVariable = [](char *n, char *v, int) -> cvar_t * { cvar_t *c = new cvar_t(); memset(c, 0, sizeof *c); c->name = strdup(n); c->string = strdup(v); c->value = (float)atof(v); g_cvars[n] = c; return c; };
	E.pfnHookUserMsg = [](char *n, pfnUserMsgHook f) -> int { if (!strcmp(n, "Nexus")) g_hook = f; return 1; };
	E.pfnAddCommand = [](char *n, void (*f)()) -> int { g_cmds[n] = f; return 1; };
	E.pfnServerCmd = [](char *c) -> int { g_srv.push_back(c); return 1; };
	E.pfnClientCmd = [](char *c) -> int { g_cl.push_back(c); return 1; };
	E.pfnPlaySoundByName = [](char *n, float v) { char b[128]; snprintf(b, sizeof b, "%s@%.2f", n, v); g_snd.push_back(b); };
	E.pfnGetScreenInfo = [](SCREENINFO *s) -> int { s->iWidth = W; s->iHeight = H; return 1; };
	E.pfnFillRGBA = [](int, int, int, int, int, int, int, int) { g_fill++; };
	E.pfnDrawConsoleString = [](int x, int, char *s) -> int { g_constr++; return x + (int)strlen(s) * 8; };
	E.pfnDrawSetTextColor = [](float, float, float) {};
	E.pfnDrawConsoleStringLen = [](const char *s, int *w, int *h) { *w = (int)strlen(s) * 8; *h = 14; };
	E.GetViewAngles = [](float *a) { memcpy(a, g_angles, sizeof g_angles); }; E.SetViewAngles = [](float *a) { memcpy(g_angles, a, sizeof g_angles); };
	E.GetLocalPlayer = []() -> cl_entity_t * { return &g_ents[1]; };
	E.GetEntityByIndex = [](int i) -> cl_entity_t * { return i >= 0 && i < 8 ? &g_ents[i] : nullptr; };
	E.pfnGetGameDirectory = []() -> const char * { return g_assets.c_str(); };
	E.GetMaxClients = []() { return 32; };
	E.pfnGetPlayerInfo = [](int i, hud_player_info_s *pi) { static char n1[] = "Tester", n2[] = "Bob"; if (i == 1) { pi->name = n1; pi->thisplayer = 1; pi->ping = 5; } else if (i == 2) { pi->name = n2; pi->ping = 40; } };
	static net_api_t NET; memset(&NET, 0, sizeof NET); NET.Status = [](net_status_t *st) { memset(st, 0, sizeof *st); st->connected = 1; st->remote_address.ip[0] = 10; st->remote_address.ip[3] = 7; st->remote_address.port = 27015; }; E.pNetAPI = &NET;
	E.COM_LoadFile = [](char *p, int, int *len) -> byte * { FILE *f = fopen((g_assets + "/" + p).c_str(), "rb"); if (!f) return nullptr; fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET); byte *d = (byte *)malloc(n + 1); if (fread(d, 1, n, f) != (size_t)n) n = 0; fclose(f); *len = (int)n; return d; };
	E.COM_FreeFile = [](void *p) { free(p); };
	memset(&EFX, 0, sizeof EFX); EFX.CL_AllocDlight = alloc_dlight;
	EFX.R_SparkShower = [](float *) { g_fx.push_back("sparks"); }; EFX.R_ParticleLine = [](float *, float *, unsigned char, unsigned char, unsigned char, float) { g_fx.push_back("beam"); };
	EFX.R_ParticleExplosion = [](float *) { g_fx.push_back("explosion"); }; E.pEfxAPI = &EFX; E.GetClientTime = []() { return (float)g_clock; };
	EV.EV_PlaySound = [](int, float *, int, const char *s, float, float, int, int) { g_fx.push_back(std::string("sound:") + s); };
	TRI.WorldToScreen = w2s; EV.EV_SetTraceHull = [](int) {}; EV.EV_PlayerTrace = trace; E.pTriAPI = &TRI; E.pEventAPI = &EV;
	memset(g_ents, 0, sizeof g_ents);
	auto ent = [](int i, float x, float y, float z, bool visible) { g_ents[i].model = g_fake_model; g_ents[i].origin[0] = x; g_ents[i].origin[1] = y; g_ents[i].origin[2] = z; g_ents[i].curstate.messagenum = visible ? 50 : 10; };
	ent(1, 0, 0, 0, true); ent(2, 250, 40, 0, true); ent(3, 200, 0, 0, false); ent(4, 900, -100, 0, true); ent(5, 300, -150, 0, true);

	// ---- start-up as the proxy drives it
	nxc::on_redraw(0, 0); ok(nxc::on_key(1, 102, "") == 1, "before Initialize every key passes");          // calls before init must be harmless
	nxc::on_initialize(&E); nxc::on_hud_init(); nxc::on_vid_init();
	ok(g_cvars.count("nexus_version") && !strcmp(g_cvars["nexus_version"]->string, NEXUS_VERSION), "client cvar nexus_version registered (the server detects Nexus with it)");
	ok(g_hook != nullptr, "user message Nexus hooked"); ok(g_cmds.count("nexus_info") == 1, "console command nexus_info registered");
	{ unsigned char m[] = {NX_OP_SET, 5, 0, NX_T_RECT, NX_F_SIZE, 0, 0, 0, 0, 0, 10, 0, 10, 0}; g_hook("Nexus", sizeof m, m); ok(elements() == 0, "ops before the handshake are ignored"); }

	// ---- replay
	FILE *f = fopen(argv[1], "rb"); if (!f) { printf("cannot open %s\n", argv[1]); return 2; }
	int c, snaps = 0; std::map<std::string, int> count_at;
	while ((c = fgetc(f)) != EOF) {
		if (c == 'T') { int ms = fgetc(f); ms |= fgetc(f) << 8; g_clock += ms / 1000.0; }
		else if (c == 'M') { int n = fgetc(f); n |= fgetc(f) << 8; std::vector<unsigned char> b(n); if (fread(b.data(), 1, n, f) != (size_t)n) break; g_hook("Nexus", n, b.data()); }
		else if (c == 'S') { int n = fgetc(f); std::string label(n, 0); if (fread(&label[0], 1, n, f) != (size_t)n) break; snaps++;
			float before[3]; memcpy(before, g_angles, sizeof before);
			if (!nogl) scene();
			int mm = 0, tex = 0; GLboolean blend = 0; if (!nogl) { glBindTexture(GL_TEXTURE_2D, 7); glGetIntegerv(GL_MATRIX_MODE, &mm); blend = glIsEnabled(GL_BLEND); }
			nxc::on_frame(g_clock); nxc::on_redraw((float)g_clock, 0);
			if (!nogl) { int mm2 = 0; glGetIntegerv(GL_MATRIX_MODE, &mm2); glGetIntegerv(GL_TEXTURE_BINDING_2D, &tex);
				ok(mm2 == mm && glIsEnabled(GL_BLEND) == blend && tex == 7 && glGetError() == GL_NO_ERROR, "GL state is restored after drawing (" + label + ")");
				snapshot(fb.data(), out + "/" + label + ".png"); }
			count_at[label] = elements();
			if (label == "hud") { ok(has_prefix(g_srv, "nexus_hello 1 " NEXUS_VERSION " 1280 720 "), "the client answered HELLO with nexus_hello (proto, version, screen, caps, token)");
				ok(count_at[label] == 10, "hud: 10 elements exist (got " + std::to_string(count_at[label]) + ")"); }
			if (label == "menu") { ok(nxc::on_key(1, '2', "slot2") == 0, "menu open: key 2 is swallowed (no weapon switch)"); ok(has(g_srv, "nexus_key 50 1"), "menu open: key 2 is reported to the server");
				ok(nxc::on_key(1, K_ESCAPE, "cancelselect") == 1, "ESC is never swallowed"); ok(nxc::on_key(1, 'w', "+forward") == 1, "unsubscribed keys pass and are not reported"); ok(!has(g_srv, "nexus_key 119 1"), "w was not sent"); }
			if (label == "world") ok(count_at[label] >= 14, "world: labels exist");
			if (label == "anim_end") ok(count_at["anim_end"] == count_at["anim"] - 1, "the element animated with remove=true deleted itself (" + std::to_string(count_at["anim"]) + " -> " + std::to_string(count_at["anim_end"]) + ")");
			if (label == "input") {
				g_srv.clear(); ok(nxc::on_key(1, K_MOUSE1, "+attack") == 0, "cursor mode: mouse1 is swallowed (no shooting)"); ok(has(g_srv, "nexus_click 777 1"), "click in the middle of the screen hits element 777 (sent: " + (g_srv.empty() ? std::string("nothing") : g_srv.back()) + ")");
				usercmd_t cmd; memset(&cmd, 0, sizeof cmd); cmd.buttons = IN_ATTACK; float lock[3]; memcpy(lock, g_angles, sizeof lock);
				for (int i = 0; i < 3; i++) nxc::createmove(fake_createmove, 0.01f, &cmd, 1);
				ok(g_angles[0] == lock[0] && g_angles[1] == lock[1], "cursor mode: the view does not turn"); ok(!(cmd.buttons & IN_ATTACK), "cursor mode: attack is removed from the command");
				if (!nogl) scene(); nxc::on_redraw((float)g_clock, 0); if (!nogl) snapshot(fb.data(), out + "/input_cursor_moved.png");
				g_srv.clear(); nxc::on_key(1, K_MOUSE1, "+attack"); ok(has(g_srv, "nexus_click 0 1"), "after moving the cursor away the click hits nothing (sent: " + (g_srv.empty() ? std::string("nothing") : g_srv.back()) + ")");
				g_srv.clear(); ok(nxc::on_key(1, 'f', "impulse 100") == 0 && has(g_srv, "nexus_key 102 1"), "bound key f: blocked and reported");
				g_cvars["nexus_keys"]->value = 0; g_srv.clear(); ok(nxc::on_key(1, 'f', "impulse 100") == 1 && g_srv.empty(), "nexus_keys 0: the player switched key reporting off"); g_cvars["nexus_keys"]->value = 1;
			}
			if (label == "flood") ok(count_at[label] >= 400, "all 400 flood elements arrived (" + std::to_string(count_at[label]) + " elements)");
			if (label == "misc") {
				ok(nxc::third_person(), "camera: third person is active"); ref_params_t rp; memset(&rp, 0, sizeof rp); rp.vieworg[2] = 17; nxc::post_calcrefdef((ref_params_s *)&rp);
				ok(fabsf(rp.vieworg[0] + 150) < 1 && fabsf(rp.vieworg[2] - 37) < 1, "camera: view moved 150 back and 20 up (" + std::to_string(rp.vieworg[0]) + ", " + std::to_string(rp.vieworg[2]) + ")");
				ok(has(g_cl, "mp3 loop sound/music/theme.mp3\n"), "music: fixed mp3 command"); ok(has(g_snd, "items/gunpickup2.wav@0.50"), "sound played at volume 0.5");
			}
			if (label == "fx") {
				client_data_t cd; memset(&cd, 0, sizeof cd); cd.fov = 90; ok(nxc::update_client_data(1, (client_data_s *)&cd) == 1 && fabsf(cd.fov - 40) < 0.5f, "fov override (" + std::to_string(cd.fov) + ")");
				ref_params_t rp; memset(&rp, 0, sizeof rp); nxc::post_calcrefdef((ref_params_s *)&rp); ok(fabsf(rp.viewangles[0]) + fabsf(rp.viewangles[1]) > 0.01f, "shake / punch move the view");
				usercmd_t cmd; memset(&cmd, 0, sizeof cmd); auto orig = [](float, usercmd_s *c, int) { c->buttons = IN_ATTACK | IN_JUMP | IN_FORWARD; c->forwardmove = 250; };
				nxc::createmove(orig, 0.01f, &cmd, 1); ok(!(cmd.buttons & (IN_ATTACK | IN_JUMP | IN_FORWARD)) && (cmd.buttons & IN_DUCK) && cmd.forwardmove == 0, "input: attack/jump/move blocked, duck forced");
				cl_entity_t *e2 = &g_ents[2], *e3 = &g_ents[3]; e3->index = 3; e2->index = 2; e3->curstate.renderfx = 0; e3->curstate.messagenum = 50;
				ok(nxc::add_entity(1, 0, (cl_entity_s *)e2) == 0, "entity 2 hidden for this viewer");
				ok(nxc::add_entity(1, 0, (cl_entity_s *)e3) == 1 && e3->curstate.renderfx == 19 && e3->curstate.rendercolor.r == 255, "entity 3 gets a glow shell");
				nxc::on_redraw((float)g_clock, 0); ok(e3->curstate.renderfx == 0, "render fields are put back after the frame (no lasting change)");
				g_ndl = 0; nxc::on_frame(g_clock); ok(g_ndl == 1 && g_dl[0].radius == 300 && g_dl[0].color.r == 255, "dynamic light allocated every frame");
				ok(std::find(g_fx.begin(), g_fx.end(), "sparks") != g_fx.end() && std::find(g_fx.begin(), g_fx.end(), "beam") != g_fx.end(), "particle effects called");
				ok(std::find(g_fx.begin(), g_fx.end(), "sound:weapons/explode3.wav") != g_fx.end(), "3D sound played");
				if (!nogl) { scene(); world_camera(); nxc::draw_world(); glMatrixMode(GL_PROJECTION); glLoadIdentity(); glMatrixMode(GL_MODELVIEW); glLoadIdentity();
					ok(glGetError() == GL_NO_ERROR, "3D shapes: no GL error"); snapshot(fb.data(), out + "/fx_world.png"); }
			}
			if (label == "fx_off") {
				client_data_t cd; memset(&cd, 0, sizeof cd); cd.fov = 90; nxc::update_client_data(1, (client_data_s *)&cd); ok(cd.fov == 90, "fov back to the game's");
				usercmd_t cmd; memset(&cmd, 0, sizeof cmd); auto orig = [](float, usercmd_s *c, int) { c->buttons = IN_ATTACK; c->forwardmove = 250; };
				nxc::createmove(orig, 0.01f, &cmd, 1); ok((cmd.buttons & IN_ATTACK) && cmd.forwardmove == 250, "input back to normal");
				ok(nxc::add_entity(1, 0, (cl_entity_s *)&g_ents[2]) == 1, "entity overrides cleared");
			}
			if (label == "url") {
				ok(nxc::on_key(1, 'w', "+forward") == 1, "link prompt: other keys still reach the game");
				g_srv.clear(); g_opened.clear(); ok(nxc::on_key(1, 'y', "") == 0, "link prompt: Y is taken by the prompt");
				ok(g_opened == "https://www.youtube.com/results?search_query=Daft%20Punk%20-%20One%20More%20Time", "Y opened exactly the requested link (" + g_opened + ")");
				ok(has(g_srv, "nexus_url 1 1"), "the answer went back to the server");
				g_opened.clear(); ok(nxc::on_key(1, 'y', "") == 1 && g_opened.empty(), "after answering, Y is a normal key again and nothing else opens");
			}
			if (label == "lua_send") {
				for (int i = 0; i < 4; i++) { g_clock += 0.3; nxc::on_frame(g_clock); }
				int need = 0; for (auto &c : g_srv) if (!c.compare(0, 15, "nexus_lua need ")) need++;
				ok(need == 7, "the client asked for the 7 scripts it does not have (need x" + std::to_string(need) + ")");
				for (int sl : {1, 2, 4, 6, 7}) ok(has(g_srv, "nexus_lua ok " + std::to_string(sl)), "script slot " + std::to_string(sl) + " started and reported ok");
				ok(has_prefix(g_srv, "nexus_lua err 3 "), "nxbad (slot 3) reported its start error");
				{ std::string e; for (auto &c : g_srv) if (!c.compare(0, 16, "nexus_lua err 3 ")) e = unhex(c.substr(16)); ok(e.find("field") != std::string::npos || e.find("nil") != std::string::npos, "nxbad error text: " + e); }
				std::string pong = up_find(g_srv, "pong"); ok(pong.find("sum=42") != std::string::npos && pong.find("deep=deep") != std::string::npos && pong.find("script=nxhud") != std::string::npos, "nxhud answered hello through nx.send: " + pong);
				ok(up_find(g_srv, "sandbox") == "ok", "sandbox self-check from inside: " + up_find(g_srv, "sandbox"));
				ok(up_find(g_srv, "bigok") == "3000", "a 3 KB server message arrived in one piece (" + up_find(g_srv, "bigok") + ")");
				int loops = 0; for (int i = 0; i < 30; i++) { auto t0 = std::chrono::steady_clock::now(); nxc::on_frame(g_clock); double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count(); if (ms > 60) loops++; }
				ok(loops == 0, "the endless loop in nxloop never holds a frame longer than its time limit");
				{ std::string e; for (auto &c : g_srv) if (!c.compare(0, 16, "nexus_lua err 5 ")) e = unhex(c.substr(16)); ok(e.find("stopped") != std::string::npos, "nxloop was switched off after repeated time-outs (" + e + ")"); }
				g_srv.clear(); { for (const char *ch : {"x", "y", "z"}) nxc::on_key(1, ch[0], ""); nxc::on_key(1, K_ENTER, ""); nxc::on_frame(g_clock); ok(nxc::on_key(1, K_ESCAPE, "") == 1, "a script never takes ESC"); }
				ok(up_find(g_srv, "tag") == "xyz", "ui textbox: typed text went to on_submit (" + up_find(g_srv, "tag") + ")");
				if (!nogl) { scene(); nxc::on_redraw((float)g_clock, 0); snapshot(fb.data(), out + "/lua_hud.png");
					scene(); world_camera(); nxc::draw_world(); glMatrixMode(GL_PROJECTION); glLoadIdentity(); glMatrixMode(GL_MODELVIEW); glLoadIdentity();
					ok(glGetError() == GL_NO_ERROR, "script draw3d: no GL error"); snapshot(fb.data(), out + "/lua_world.png"); }
				{ auto t0 = std::chrono::steady_clock::now(); for (int i = 0; i < 50; i++) { if (!nogl) scene(); nxc::on_redraw((float)g_clock, 0); } double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() / 50;
				  printf("   lua HUD + ui window: %.2f ms per frame (%s)\n", ms, nogl ? "engine fallback" : "OSMesa software GL"); }
			}
			if (label == "lua_check") { nxc::on_frame(g_clock); ok(has_prefix(g_srv, "nexus_lua need 8 "), "the changed nxlib (new slot 8) is requested");
				g_srv.clear(); ok(nxc::on_key(1, 'k', "") == 0, "a script swallowed key k"); nxc::on_frame(g_clock); ok(up_find(g_srv, "key") == "107", "and sent it to the server (" + up_find(g_srv, "key") + ")"); }
			if (label == "clear") { ok(count_at[label] == 0, "clear: no elements left"); ok(!nxc::third_person(), "camera off"); ok(has(g_cl, "mp3 stop\n"), "music stopped"); }
			(void)before;
		}
	}
	fclose(f); ok(snaps >= 9, "all snapshots were taken");
	if (nogl) ok(g_fill > 20 && g_constr > 20, "without OpenGL the engine's own 2D calls are used (" + std::to_string(g_fill) + " fills, " + std::to_string(g_constr) + " strings)");

	// ---- hostile input: the client must stay inside its rules whatever a server sends
	auto send = [&](std::string b) { g_hook("Nexus", (int)b.size(), (void *)b.data()); };
	auto str = [](const std::string &s) { return std::string(1, (char)s.size()) + s; };
	g_snd.clear(); g_cl.clear();
	send(std::string(1, (char)NX_OP_SOUND) + "\xff" + str("../../evil.wav")); send(std::string(1, (char)NX_OP_SOUND) + "\xff" + str("x.mp3"));
	send(std::string(1, (char)NX_OP_MUSIC) + "\x01" + str("a.mp3;quit")); send(std::string(1, (char)NX_OP_MUSIC) + "\x01" + str("a b\";quit;\".mp3")); send(std::string(1, (char)NX_OP_MUSIC) + "\x01" + str("/etc/x.mp3"));
	ok(g_snd.empty() && g_cl.empty(), "bad sound / music names are refused (no command injection, no path escape)");
	{ g_clock += 10; const char *bad[] = {"http://a.com/", "javascript:alert(1)", "file:///C:/x", "https://user@evil.com/", "https://a.com:8080/", "https://a.com/\"x", "https://a b.com/", "https://localhost/", "https://a.com/\\x"};
	  int k = 10; for (const char *u : bad) { g_srv.clear(); g_opened.clear(); std::string b(1, (char)NX_OP_URL); b += (char)(k & 255); b += (char)0; b += str(u); b += str("x"); send(b);
	    ok(has(g_srv, "nexus_url " + std::to_string(k) + " 4") && g_opened.empty(), std::string("bad link refused: ") + u); k++; }
	  g_srv.clear(); std::string b(1, (char)NX_OP_URL); b += (char)50; b += (char)0; b += str("https://www.youtube.com/watch?v=abc"); b += str("A song"); send(b);
	  std::string b2(1, (char)NX_OP_URL); b2 += (char)51; b2 += (char)0; b2 += str("https://www.youtube.com/"); b2 += str("spam"); send(b2);
	  ok(has(g_srv, "nexus_url 51 3"), "a second link while one prompt is open is refused (busy)");
	  if (!nogl) { scene(); nxc::on_redraw(0, 0); snapshot(fb.data(), out + "/url_prompt.png"); }
	  g_srv.clear(); g_clock += 21; nxc::on_redraw(0, 0); ok(has(g_srv, "nexus_url 50 0") && g_opened.empty(), "no answer in 20 s = declined, nothing opened");
	  g_cvars["nexus_urls"]->value = 0; g_srv.clear(); g_clock += 10; send(b); ok(has(g_srv, "nexus_url 50 2"), "nexus_urls 0: links are refused without asking"); g_cvars["nexus_urls"]->value = 1; }
	{ std::string k(1, (char)NX_OP_KEYS); k += (char)3; k += (char)K_ESCAPE; k += (char)1; k += '`'; k += (char)1; k += 'x'; k += (char)1; send(k);
	  ok(nxc::on_key(1, K_ESCAPE, "") == 1 && nxc::on_key(1, '`', "toggleconsole") == 1 && nxc::on_key(1, 'x', "") == 0, "ESC and the console key cannot be captured, other keys can"); }
	{ std::string k(1, (char)NX_OP_KEYS); k += (char)0; send(k); }
	send(std::string(1, (char)NX_OP_SET) + std::string("\x09\x00\x03\x80\x00", 5) + str("../../../secret.png")); if (!nogl) nxc::on_redraw(0, 0);
	unsigned seed = 12345; auto rnd = [&]() { seed = seed * 1103515245u + 12345u; return (seed >> 16) & 0xFF; };
	for (int i = 0; i < 30000; i++) { int n = 1 + rnd() % 60; std::string b; for (int j = 0; j < n; j++) b += (char)rnd(); if (i % 3 == 0) b[0] = (char)(2 + rnd() % 12); if (b[0] == NX_OP_MUSIC || b[0] == NX_OP_SOUND) b[0] = NX_OP_SET; send(b); if (i % 500 == 0) { g_clock += 0.3; nxc::on_redraw(0, 0); } }
	ok(elements() <= NEXUS_MAX_ELEMS, "30000 random messages: no crash, element limit holds (" + std::to_string(elements()) + ")");
	ok(g_srv.size() < 400, "random messages do not make the client spam the server");
	nxc::on_vid_init(); ok(elements() == 0 && !nxc::third_person(), "map change (HUD_VidInit) drops the session");
	g_srv.clear(); ok(nxc::on_key(1, 'f', "") == 1 && g_srv.empty(), "no session: nothing is reported");
	g_cvars["nexus_enable"]->value = 0; { unsigned char m[] = {NX_OP_HELLO, 7, 0}; g_hook("Nexus", 3, m); } ok(g_srv.empty(), "nexus_enable 0: HELLO is not answered"); g_cvars["nexus_enable"]->value = 1;


	// ---- client Lua: hostile scripts, injected directly (the session from the replay is over: greet again)
	g_srv.clear(); { unsigned char m[] = {NX_OP_HELLO, 11, 0}; g_hook("Nexus", 3, m); }
	{ int caps = 0; for (auto &c : g_srv) { int a, b, w, h, cp; char v[32]; if (sscanf(c.c_str(), "nexus_hello %d %31s %d %d %d %d", &a, v, &w, &h, &cp, &b) == 6) caps = cp; }
	  ok(caps & NX_CAP_LUA, "the client reports NX_CAP_LUA in its hello (caps " + std::to_string(caps) + ")"); }
	int lslot = 300;
	auto u32s = [](uint32_t v) { std::string b; for (int i = 0; i < 4; i++) b += (char)((v >> (8 * i)) & 255); return b; };
	auto u16s = [](int v) { std::string b; b += (char)(v & 255); b += (char)((v >> 8) & 255); return b; };
	auto script = [&](const std::string &name, const std::string &src, bool bad_hash = false, bool gap = false) {
		int slot = lslot++; uint32_t h = nxcodec::fnv1a(src.data(), src.size()) ^ (bad_hash ? 1u : 0u); std::string pk = nxcodec::lz_pack(src); bool lz = pk.size() < src.size(); if (!lz) pk = src;
		std::string b(1, (char)NX_OP_LUA); b += (char)NX_LUA_OFFER; b += u16s(slot) + u32s(h) + u32s((uint32_t)src.size()) + u32s((uint32_t)pk.size()); b += (char)(lz ? 1 : 0); b += str(name); send(b);
		for (size_t pos = 0; pos < pk.size(); pos += 170) { if (gap && pos == 0) continue; std::string c(1, (char)NX_OP_LUA); c += (char)NX_LUA_CHUNK; c += u16s(slot) + u32s((uint32_t)pos); c += str(pk.substr(pos, 170)); send(c); }
		return slot; };
	auto frames = [&](int n) { for (int i = 0; i < n; i++) { g_clock += 0.02; nxc::on_frame(g_clock); } g_clock += 1.1; nxc::on_frame(g_clock); };   // + a new rate-limit second
	auto err_of = [&](int slot) { std::string e; std::string p = "nexus_lua err " + std::to_string(slot) + " "; for (auto &c : g_srv) if (!c.compare(0, p.size(), p)) e = unhex(c.substr(p.size())); return e; };
	auto okd = [&](int slot) { return has(g_srv, "nexus_lua ok " + std::to_string(slot)); };
	g_srv.clear();
	{ auto t0 = std::chrono::steady_clock::now(); int sl = script("patternbomb", "local s = string.rep('a', 40000)\nlocal r = string.find(s, string.rep('a*', 24) .. 'b')\n"); frames(1);
	  double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
	  ok(err_of(sl).find("too long") != std::string::npos && ms < 2000, "a catastrophic pattern is stopped by the watchdog (" + std::to_string((int)ms) + " ms): " + err_of(sl)); }
	{ int sl = script("recursion", "local function f(n) return f(n + 1) + 1 end\nf(1)\n"); frames(1); ok(!err_of(sl).empty(), "endless recursion fails cleanly: " + err_of(sl).substr(0, 60)); }
	{ int sl = script("coloop", "local co = coroutine.wrap(function() while true do end end)\nco()\n"); frames(1); ok(err_of(sl).find("too long") != std::string::npos, "an endless loop inside a coroutine is stopped: " + err_of(sl).substr(0, 60)); }
	{ int sl = script("membomb", "local t = {}\nnx.on('frame', function() for i = 1, 100000 do t[#t + 1] = string.rep('x', 1000) .. i end end)\n"); frames(40);
	  ok(err_of(sl).find("stopped") != std::string::npos && err_of(sl).find("memory") != std::string::npos, "a memory bomb hits nexus_lua_mem and is switched off at once: " + err_of(sl).substr(0, 80));
	  g_con.clear(); g_cmds["nexus_lua_list"](); bool listed = false; for (auto &l : g_con) if (l.find("membomb") != std::string::npos && l.find("FAILED") != std::string::npos) listed = true; ok(listed, "nexus_lua_list shows the failed script"); }
	{ int sl = script("ok_after", "nx.send('alive', collectgarbage('count') < 48 * 1024)\n"); frames(2); ok(okd(sl) && up_find(g_srv, "alive") == "true", "after all that, a normal script still starts and memory was released"); }
	{ int sl = script("swallow_all", "nx.on('key', function() return true end)\n"); frames(1); ok(okd(sl), "swallow_all started");
	  ok(nxc::on_key(1, K_ESCAPE, "cancelselect") == 1 && nxc::on_key(1, '`', "toggleconsole") == 1, "a script can never take ESC or the console key"); ok(nxc::on_key(1, 'w', "+forward") == 0, "other keys can be taken"); }
	{ g_srv.clear(); int sl = script("spam", "local n = 0\nfor i = 1, 100 do if nx.send('spam', i) then n = n + 1 end end\nnx.timer(1.5, function() nx.send('spam_n', n) end)\n"); frames(1); g_clock += 2; frames(2);
	  int firsts = 0; for (auto &c : g_srv) if (!c.compare(0, 11, "nexus_lm 3 ")) firsts++; ok(okd(sl) && firsts <= 21, "nx.send is rate limited (" + std::to_string(firsts) + " messages left the client)"); ok(up_find(g_srv, "spam_n") == std::to_string(firsts - 1), "nx.send told the script which messages were refused (" + up_find(g_srv, "spam_n") + ", err " + err_of(sl) + ")"); }
	{ g_srv.clear(); int sl = script("damaged", "print('never runs')\n", true); frames(1); ok(err_of(sl).find("damaged") != std::string::npos, "a download with the wrong hash is refused: " + err_of(sl)); }
	{ g_srv.clear(); int sl = script("gap", "nx.send('gap', 1)\n" + std::string(400, '-') + "\n", false, true); frames(2); ok(!okd(sl) && err_of(sl).empty() && up_find(g_srv, "gap") == "(none)", "chunks with a gap are ignored (the script never runs)");
	  std::string u(1, (char)NX_OP_LUA); u += (char)NX_LUA_UNLOAD; u += u16s(sl); send(u); frames(1); }   // a stalled download blocks the scripts after it (order is kept): the server unloads it
	{ g_srv.clear(); g_con.clear(); int sl = script("store_w", "storage.set('best', {score = 1234, name = 'Tester'})\nlocal ok, e = pcall(storage.set, 'huge', string.rep('x', 70000))\nnx.send('store_full', not ok)\n"); frames(2);
	  ok(okd(sl) && up_find(g_srv, "store_full") == "true", "storage refuses more than 64 KB per server (" + up_find(g_srv, "store_full") + ", err " + err_of(sl) + ")");
	  if (getenv("NXDBG")) { for (auto &l : g_con) printf("CON %s", l.c_str()); for (auto &l : g_srv) printf("SRV %s\n", l.c_str()); }
	  nxc::on_vid_init(); { unsigned char m[] = {NX_OP_HELLO, 12, 0}; g_hook("Nexus", 3, m); } g_srv.clear();
	  int s2 = script("store_r", "local v = storage.get('best')\nnx.send('store_back', v and v.score)\n"); frames(2);
	  ok(okd(s2) && up_find(g_srv, "store_back") == "1234", "storage survives a reconnect (kept on this PC, per server): " + up_find(g_srv, "store_back")); }
	{ g_srv.clear(); int sl = script("api_rules", "local ok1 = pcall(draw.rect, 0, 0, 1, 1, 'red')\nlocal ok2 = pcall(input.keynum, 'nokey')\nlocal ok3 = pcall(nx.send, 'x', function() end)\nlocal ok4 = pcall(sound.play, '../../x.wav')\nlocal ok5 = pcall(sound.music, 'a b.mp3')\nnx.send('rules', not ok1 and not ok2 and not ok3 and not ok4 and not ok5)\n"); frames(1);
	  ok(up_find(g_srv, "rules") == "true", "API misuse raises errors (draw outside draw, bad key, function in a message, bad sound / music path)"); ok(g_cl.empty() || !has_sub(g_cl, "a b"), "no command was built from a bad music name"); }
	{ g_srv.clear(); g_cvars["nexus_lua"]->value = 0; int sl = script("off", "nx.send('off', 1)\n"); frames(1); ok(err_of(sl).find("switched off") != std::string::npos, "nexus_lua 0: the player refuses server scripts (" + err_of(sl) + ")");
	  g_srv.clear(); { unsigned char m[] = {NX_OP_HELLO, 13, 0}; g_hook("Nexus", 3, m); } int caps = -1; for (auto &c : g_srv) { int a, b, w, h, cp; char v[32]; if (sscanf(c.c_str(), "nexus_hello %d %31s %d %d %d %d", &a, v, &w, &h, &cp, &b) == 6) caps = cp; }
	  ok(caps >= 0 && !(caps & NX_CAP_LUA), "nexus_lua 0: the client does not report Lua to servers"); g_cvars["nexus_lua"]->value = 1; { unsigned char m[] = {NX_OP_HELLO, 14, 0}; g_hook("Nexus", 3, m); } }
	{ // ---- the shipped examples (addons/xmod/client/examples) with the ui library, fed like the demo plugin feeds them
	  auto rd = [](const std::string &f) { std::string d; FILE *fp = fopen(f.c_str(), "rb"); if (fp) { char b[4096]; size_t n; while ((n = fread(b, 1, sizeof b, fp)) > 0) d.append(b, n); fclose(fp); } return d; };
	  std::string X = getenv("NX_ADDONS") ? getenv("NX_ADDONS") : "../../addons/xmod/client";
	  auto msg = [&](const std::string &name, const std::string &nxv) { std::string b(1, (char)NX_OP_LUA); b += (char)NX_LUA_MSG; b += (char)3; b += str(name); b += str(nxv); send(b); };
	  auto kv = [](nxcodec::W &w, const char *k, double v) { w.str(k, strlen(k)); w.num(v); };
	  g_srv.clear(); g_con.clear();
	  std::string ui = rd(X + "/lib/ui.lua"), hud = rd(X + "/examples/hud.lua"), radar = rd(X + "/examples/radar.lua"), shop = rd(X + "/examples/shop.lua");
	  ok(!ui.empty() && !hud.empty() && !radar.empty() && !shop.empty(), "examples found in " + X);
	  int s_ui = script("ui", ui), s_hud = script("demo_hud", hud), s_rad = script("demo_radar", radar), s_shop = script("demo_shop", shop); frames(2);
	  { nxcodec::W w; w.u8(nxcodec::NXV_TABLE); w.u16(4); kv(w, "hp", 55); kv(w, "ap", 80); kv(w, "money", 4200); kv(w, "kills", 3); msg("stats", w.b); }
	  { nxcodec::W w; w.u8(nxcodec::NXV_TABLE); w.u16(2); w.str("money", 5); w.num(4200); w.str("items", 5); w.u8(nxcodec::NXV_TABLE); w.u16(2);
	    const char *it[2][2] = {{"ak47", "AK-47"}, {"awp", "AWP"}}; int pr[2] = {2700, 4750};
	    for (int i = 0; i < 2; i++) { w.num(i + 1); w.u8(nxcodec::NXV_TABLE); w.u16(3); w.num(1); w.str(it[i][0], strlen(it[i][0])); w.num(2); w.str(it[i][1], strlen(it[i][1])); w.num(3); w.num(pr[i]); } msg("shop", w.b); }
	  { nxcodec::W w; w.u8(nxcodec::NXV_TABLE); w.u16(4); for (int i = 0; i < 4; i++) { w.num(i + 1); w.num(i == 3 ? 120 : 100 * i); } msg("hit", w.b); }
	  { nxcodec::W w; w.u8(nxcodec::NXV_TABLE); w.u16(1); w.num(2); w.u8(nxcodec::NXV_TRUE); msg("radar_team", w.b); }
	  frames(3);
	  ok(nxc::on_key(1, K_F7, "") == 0, "examples: F7 is taken by the shop script");
	  frames(10);
	  for (int i = 0; i < 20; i++) { g_clock += 0.05; nxc::on_frame(g_clock); if (!nogl) scene(); nxc::on_redraw((float)g_clock, 0); }
	  if (!nogl) snapshot(fb.data(), out + "/lua_examples.png");
	  for (auto p : {std::make_pair(s_ui, "ui"), std::make_pair(s_hud, "hud"), std::make_pair(s_rad, "radar"), std::make_pair(s_shop, "shop")})
	    ok(okd(p.first) && err_of(p.first).empty(), std::string("example ") + p.second + " runs without errors (" + err_of(p.first) + ")");
	  if (getenv("NXDBG")) for (auto &l : g_con) printf("CON %s", l.c_str());
	  ok(nxc::on_key(1, K_F7, "") == 0, "examples: F7 closes the shop again"); frames(2); }
	{ unsigned rs = 777; auto rr = [&]() { rs = rs * 1103515245u + 12345u; return (rs >> 16) & 0xFF; };
	  for (int i = 0; i < 20000; i++) { std::string b(1, (char)NX_OP_LUA); b += (char)(1 + rr() % 6); int n = rr() % 50; for (int j = 0; j < n; j++) b += (char)rr(); send(b); if (i % 400 == 0) { g_clock += 0.05; nxc::on_frame(g_clock); if (!nogl) nxc::on_redraw(0, 0); } }
	  ok(true, "20000 random Lua messages: no crash"); }
	nxc::on_vid_init();
	// ---- client plugin (only when the test put one into <assets>/nexus/)
	g_con.clear(); g_cmds["nexus_info"](); bool plug = false; for (auto &l : g_con) if (l.find("fps_plugin") != std::string::npos) plug = true;
	if (getenv("EXPECT_PLUGIN")) {
		ok(plug, "client plugin from nexus/plugins.ini is loaded");
		{ unsigned char m[] = {NX_OP_HELLO, 9, 0}; g_hook("Nexus", 3, m); } g_srv.clear();
		send(std::string(1, (char)NX_OP_DATA) + str("fps.query") + str("")); ok(has_prefix(g_srv, "nexus_data fps.value "), "plugin answered a data message through api->send (" + (g_srv.empty() ? std::string("nothing") : g_srv.back()) + ")");
		g_clock += 1; nxc::on_frame(g_clock); if (!nogl) { scene(); nxc::on_redraw(0, 0); snapshot(fb.data(), out + "/plugin.png"); }
	} else ok(!plug, "no plugins.ini -> no plugin is loaded");
	nxc::on_shutdown();
	if (ctx) OSMesaDestroyContext(ctx);
	printf("NEXUS CLIENT TEST DONE (%s): %d passed, %d failed\n", nogl ? "engine fallback" : "OpenGL", pass, fail);
	return fail ? 1 : 0;
}
