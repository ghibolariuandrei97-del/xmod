> **Updated for Codex 1.2.1.** Codex can now read **every member variable by name** on Linux and Windows, it finds **every vtable with its class name on Windows too** (from mp.dll's RTTI), and `codex_research` 2.0 writes the full catalog for both platforms. Below: what changed, a full tutorial, and large excerpts of the real output so you can see what you get before installing anything.

`codex_research` scans the game DLL and writes **everything you can call, hook or read** into one text file. It only **reads**: nothing is hooked or patched.

**Downloads**
- [`xmod_codex_1.2.1.zip`](https://github.com/ghibolariuandrei97-del/xmod/blob/main/xmod_codex_1.2.1.zip): Codex itself. `codex_research.lua` and both gamedata files are already inside, so `xcmd` installs everything.
- Repo folder [`codex_research/`](https://github.com/ghibolariuandrei97-del/xmod/tree/main/codex_research):
  - [`codex_research.lua`](https://github.com/ghibolariuandrei97-del/xmod/blob/main/codex_research/codex_research.lua) (2.0)
  - [`codex_gamedata.txt`](https://github.com/ghibolariuandrei97-del/xmod/blob/main/codex_research/codex_gamedata.txt): **Linux** `cs.so`, ReGameDLL 5.30.0.814
  - [`codex_gamedata_windows.txt`](https://github.com/ghibolariuandrei97-del/xmod/blob/main/codex_research/codex_gamedata_windows.txt): **Windows** `mp.dll`, same build, with a signature for every function
- Wiki: [Codex — Fields & Catalog](https://github.com/ghibolariuandrei97-del/xmod/wiki/Codex-Fields-Catalog)

### What is in the files

| | Linux `cs.so` | Windows `mp.dll` |
|---|---|---|
| classes with vtables | **652** | **754** (found through RTTI) |
| virtual functions (vindex) | **22,321** | **21,589**, of which **20,217** have the Linux name + a signature |
| non-virtual class functions | **1,690** | 128 found again by their xref string |
| free functions | **745** | |
| functions with a portable `xref` string | **142** | 128 of them (90%) find exactly one function in mp.dll |
| entity classnames | **205** | the mp.dll exports |
| member variables (pdata) | **1,805**, with **Linux and Windows** offsets | same database |
| engine functions / game DLL API | 157 / 52 | |

---

## Part 1 — Install and run

Requires **xmod 0.4.2+** and **Codex 1.2.1**.

1. Install Codex. Either run `xcmd install codex`, or unzip `xmod_codex_1.2.1.zip` into `cstrike/`.
2. That's it. `configs/plugins-codex.ini` already enables `codex_research.lua`, and both 5.30 gamedata files are already in `addons/xmod/data/`.

Server console / rcon:
```
codex_research                  -> the whole catalog
codex_research CBasePlayer      -> only what contains "CBasePlayer" (a whole class when the class name matches)
codex_research TakeDamage       -> every TakeDamage of every class, with its vindex
codex_research +sigs CBot       -> with a unique signature for every function listed (slower: use a filter)
```
```
[codex_research] scanning the game DLL ...
[codex_research] done in 1 s -> addons/xmod/data/codex_gamedata.txt (28927 lines)
[codex_research] SUMMARY: 652 classes with vtables, 22321 virtual slots, 1690 class functions + 745 free functions (142 with an xref for Windows), 205 entity classnames, 1805 member variables, 157 engine functions, 52 game DLL API functions
```
- **Linux** writes `data/codex_gamedata.txt`.
- **Windows** writes `data/codex_gamedata_windows.txt`. It reads the Linux file from `data/` to put a name on every vtable slot and to find the xref functions in mp.dll.
- The scan is spread over several frames, so the server never stalls.
- **Do you need to run it?** On ReGameDLL **5.30.0.814**, no: the shipped files are exactly what you would get. Run it after a ReGameDLL update (offsets change, and a new virtual function shifts every vindex after it), or on another game DLL.

Console helpers (Codex 1.2):
```
codex class 1                    -> entity 1 is a CBasePlayer
codex field 1 m_iAccount         -> CBasePlayer  m_iAccount  int  L480 W460 = 800
codex field CBasePlayer m_fl     -> every float field of CBasePlayer whose name starts with m_fl
codex vtables CBasePlayer        -> CBasePlayer 88 slots, CBasePlayerAmmo ..., CBasePlayerItem ..., CBasePlayerWeapon ...
codex vtable 1 Jump              -> [ 76] game+14xxxx  CBasePlayer::Jump()
```

---

## Part 2 — Reading the files

### 2.1 Virtual functions: `[N]` is the vindex
```
class CBasePlayer  (88 virtual functions, vtable +2C4EA0)
  [ 12] CBasePlayer::TakeDamage(entvars_s*, entvars_s*, float, int)
  [ 15] CBaseMonster::BloodColor()   (inherited)
```
- `[N]` is the slot in the vtable. This is what Codex's `vindex = N` uses, and what AMXX calls the Ham offset.
- `(inherited)` means the class uses the parent's version of that function.
- The parameters tell you exactly what to put in `args` (type table in Part 3).

### 2.2 Non-virtual functions: `symbol` on Linux, `xref` on Windows
```
  +146AC0  CBasePlayer::GiveNamedItem(char const*)   xref "NULL Ent in GiveNamedItem!"
```
- `+146AC0` is the offset in `cs.so`. On Linux you use the name instead: `symbol = "CBasePlayer::GiveNamedItem"`.
- `xref "…"` is a string that **only this function** uses. Codex finds the same function on Windows with `xref = "…"`. Of these strings, 90% find exactly one function in mp.dll.

### 2.3 The Windows file: addresses and signatures for mp.dll
```
class CBasePlayer  (88 virtual functions, vtable +1533F0)
  [ 12] CBasePlayer::TakeDamage(entvars_s*, entvars_s*, float, int)   +075C30   sig "55 8B EC ..."
```
- A virtual function doesn't need the signature: `vindex` is enough, and it is the same on both platforms.
- **Exception:** a class with a virtual destructor has **one slot fewer on Windows**. GCC emits two destructor entries, MSVC one. The file says so on the class line (`one destructor slot less than Linux`). On Windows, use the Windows file's index.
- Use the signature for non-virtual functions, or as a backup: `sig = { windows = "..." }`.

### 2.4 Member variables: L = Linux offset, W = Windows offset
```
class CBasePlayer : CBaseMonster  (size L 2512, W 2492)
  L476   W456   int        m_iTeam                        TeamName
  L794   W774   bool       m_bHasDefuser                  _Bool
  L1512  W1492  entity     m_pActiveItem                  CBasePlayerItem *
```
You never need these numbers in code: `cx.field(id, "m_iTeam")` picks the right one for the platform.

---

## Part 3 — Tutorial: from a line in the file to working code

Every example uses the helper library. Call Codex inside `cx.ready(...)`, and register `xmod.on("codex:...")` handlers at file level.
```lua
local cx = require("codex")
```

### 3.1 Read and write member variables (new in 1.2)
```lua
xmod.cmd.say("/me", "", function(id)
  local team  = cx.field(id, "m_iTeam")              -- 1 = T, 2 = CT
  local money = cx.field(id, "m_iAccount")
  local kits  = cx.field(id, "m_bHasDefuser")        -- true / false
  local wpn   = cx.field(id, "m_pActiveItem")        -- entity index of the weapon in hand (-1 = none)
  xmod.msg.chat(id, ("team %d, $%d, defuser %s, weapon entity %d (%s)"):format(team, money, tostring(kits), wpn,
                     wpn > 0 and cx.class_of(wpn) or "-"))
end)

xmod.cmd.say("/rich", "b", function(id) cx.set_field(id, "m_iAccount", 16000) end)

cx.field(id, "m_rgAmmo", 2)                  -- arrays: 0-based index, bounds checked
cx.field(id, "m_hObserverTarget")            -- EHANDLE -> entity index (-1 = none or stale)
cx.field(id, "CBaseMonster.m_flNextAttack")  -- "Class.field": search that class only
cx.field_info(id, "m_iTeam")                 -- { class, type, offset, linux, windows, count, ctype }
cx.field_list("CBasePlayer")                 -- every field, inherited ones first
```

### 3.2 Types: C++ in the file → Codex
| C++ | Codex `args` / `ret` | in `cx.field` |
|---|---|---|
| `int`, enums (`TeamName`, `RewardType`...) | `"int"` | number |
| `float` / `bool` | `"float"` / `"bool"` | number / boolean |
| `char const*` read during the call | `"string"` | |
| `char const*` the game keeps (classnames, models) | `"astring"` | |
| `char[N]` | | Lua string |
| `entvars_s*` / `edict_s*` | `"entvars"` / `"edict"` | entity index |
| `CBaseEntity*`, `CBasePlayer*`, `CBasePlayerItem*`... | `"entity"` | entity index (-1 = NULL) |
| `EntityHandle<...>` / `EHANDLE` | | entity index (-1 = none) |
| `Vector const&` / `Vector` by value | `"vector"` / `"vecval"` | `{x, y, z}` |
| `string_t` / `QString` | `"string_t"` | Lua string |
| other pointers | `"ptr"` | number |

Member functions always use `conv = "thiscall"`. `this` is the first Lua argument, and `args` lists only the parameters after `this`.

### 3.3 Hook a virtual function (`[76] CBasePlayer::Jump()`)
```lua
local jumps = {}
cx.ready(function()
  cx.define({ Player_Jump = { conv = "thiscall", this = "entity", vindex = 76, args = {}, ret = "void" } })
  cx.hook("Player_Jump", { class = "player" })      -- vtable hook: every CBasePlayer
end)
xmod.on("codex:Player_Jump", function(id) jumps[id] = (jumps[id] or 0) + 1 end)
```

### 3.4 Change an argument (`[12] CBasePlayer::TakeDamage(entvars_s*, entvars_s*, float, int)`)
```lua
cx.ready(function()
  cx.define({ Player_TakeDamage = { conv = "thiscall", this = "entity", vindex = 12,
                                    args = { "entvars", "entvars", "float", "int" }, ret = "int" } })
  cx.hook("Player_TakeDamage", { class = "player" })
end)
xmod.on("codex:Player_TakeDamage", function(victim, inflictor, attacker, damage, bits)
  if bits & 32 ~= 0 then xmod.hook.set_arg(3, damage * 0.5) end      -- DMG_FALL: half the fall damage
end)
```

### 3.5 Call a function (`[84] CBasePlayer::RoundRespawn()`)
```lua
cx.ready(function()
  cx.define({ Player_RoundRespawn = { conv = "thiscall", this = "entity", vindex = 84, args = {}, ret = "void" } })
end)
xmod.cmd.say("/respawn", "b", function(id)
  if not xmod.player.alive(id) then cx.try("Player_RoundRespawn", id) end   -- try = guarded call
end)
```

### 3.6 A non-virtual function on both platforms (`CBasePlayer::GiveNamedItem`)
```lua
cx.ready(function()
  cx.define({ GiveNamedItem = { conv = "thiscall", this = "entity", args = { "astring" }, ret = "void",
                                symbol = "CBasePlayer::GiveNamedItem",          -- Linux
                                xref   = "NULL Ent in GiveNamedItem!" } })      -- Windows (from the catalog)
  cx.hook("GiveNamedItem")
end)
xmod.on("codex:GiveNamedItem", function(id, item)
  if item == "weapon_awp" and cx.field(id, "m_iTeam") == 1 then return xmod.HC_SUPERCEDE end   -- no AWP for T
end)
```

### 3.7 Game rules: an object that isn't an entity (`[67] CHalfLifeMultiplay::CheckWinConditions()`)
```lua
local C = xmod.codex
cx.ready(function()
  C.func{ name = "GR_CheckWin", module = "game", conv = "thiscall", this = "ptr", vindex = 67, ret = "void" }
end)
local gr = C.read(C.symbol("game", "g_pGameRules"), "ptr")    -- Linux; see Codex-Recipes for Windows
C.call("GR_CheckWin", gr)
print(C.class_of(gr))                                         -- "CHalfLifeMultiplay"
```

### 3.8 What a handler can do
| goal | pre | post |
|---|---|---|
| change a number/entity argument | `xmod.hook.set_arg(n, v)` | |
| change a string/vector argument | `codex.set_arg(n, v)` | |
| skip the original | `return xmod.HC_SUPERCEDE[, value]` | |
| replace the return value | | `return xmod.HC_SUPERCEDE, value` |
| read the return value | | last argument, or `codex.ret()` |

### 3.9 ReGameDLL notes
- **`X` and `X_OrigFunc`.** `CBasePlayer::AddAccount` is the entry point: it runs the ReAPI hook chain first. `CBasePlayer::AddAccount_OrigFunc` is the real code. Hook the first to run before ReAPI plugins, the second to run after them.
- **`CCSPlayer`, `CCSEntity`, `CAPI_*`, `CReGameHookchains`, `IHookChainImpl<…>`** are ReGameDLL's API layer. The game logic lives in `CBasePlayer`, `CBaseEntity`...
- **Prefer existing events.** If xmod already has a `reapi:*` / `ham:*` event, use it. Codex is for everything else.
- **Exact prototypes.** A wrong `args` list can crash the server, especially on Windows. When unsure, call the function once with `cx.try` first.

---

## Part 4 — Real output (ReGameDLL 5.30.0.814)

<details><summary><b>CBasePlayer — all 88 virtual functions (Linux)</b></summary>

```
class CBasePlayer  (88 virtual functions, vtable +2C4EA0)
  [  0] CBasePlayer::Spawn()
  [  1] CBasePlayer::Precache()
  [  2] CBaseEntity::Restart()   (inherited)
  [  3] CBaseMonster::KeyValue(KeyValueData_s*)   (inherited)
  [  4] CBasePlayer::Save(CSave&)
  [  5] CBasePlayer::Restore(CRestore&)
  [  6] CBasePlayer::ObjectCaps()
  [  7] CBaseEntity::Activate()   (inherited)
  [  8] CBaseEntity::SetObjectCollisionBox()   (inherited)
  [  9] CBasePlayer::Classify()
  [ 10] CBaseEntity::DeathNotice(entvars_s*)   (inherited)
  [ 11] CBasePlayer::TraceAttack(entvars_s*, float, Vector, TraceResult*, int)
  [ 12] CBasePlayer::TakeDamage(entvars_s*, entvars_s*, float, int)
  [ 13] CBasePlayer::TakeHealth(float, int)
  [ 14] CBasePlayer::Killed(entvars_s*, int)
  [ 15] CBaseMonster::BloodColor()   (inherited)
  [ 16] CBaseEntity::TraceBleed(float, Vector, TraceResult*, int)   (inherited)
  [ 17] CBaseEntity::IsTriggered(CBaseEntity*)   (inherited)
  [ 18] CBaseEntity::MyMonsterPointer()   (inherited)
  [ 19] CBaseEntity::MySquadMonsterPointer()   (inherited)
  [ 20] CBaseToggle::GetToggleState()   (inherited)
  [ 21] CBasePlayer::AddPoints(int, int)
  [ 22] CBasePlayer::AddPointsToTeam(int, int)
  [ 23] CBasePlayer::AddPlayerItem(CBasePlayerItem*)
  [ 24] CBasePlayer::RemovePlayerItem(CBasePlayerItem*)
  [ 25] CBasePlayer::GiveAmmo(int, char const*, int)
  [ 26] CBaseToggle::GetDelay()   (inherited)
  [ 27] CBaseEntity::IsMoving()   (inherited)
  [ 28] CBaseEntity::OverrideReset()   (inherited)
  [ 29] CBaseEntity::DamageDecal(int)   (inherited)
  [ 30] CBaseEntity::SetToggleState(int)   (inherited)
  [ 31] CBasePlayer::OnCreate()
  [ 32] CBasePlayer::OnDestroy()
  [ 33] CBaseEntity::OnControls(entvars_s*)   (inherited)
  [ 34] CBasePlayer::IsSneaking()
  [ 35] CBasePlayer::IsAlive()
  [ 36] CBaseEntity::IsBSPModel()   (inherited)
  [ 37] CBaseEntity::ReflectGauss()   (inherited)
  [ 38] CBaseEntity::HasTarget(QString)   (inherited)
  [ 39] CBaseEntity::IsInWorld()   (inherited)
  [ 40] CBasePlayer::IsPlayer()
  [ 41] CBasePlayer::IsNetClient()
  [ 42] CBasePlayer::TeamID()
  [ 43] CBaseEntity::GetNextTarget()   (inherited)
  [ 44] CBaseEntity::Think()   (inherited)
  [ 45] CBaseEntity::Touch(CBaseEntity*)   (inherited)
  [ 46] CBaseEntity::Use(CBaseEntity*, CBaseEntity*, USE_TYPE, float)   (inherited)
  [ 47] CBaseEntity::Blocked(CBaseEntity*)   (inherited)
  [ 48] CBaseEntity::Respawn()   (inherited)
  [ 49] CBaseEntity::UpdateOwner()   (inherited)
  [ 50] CBasePlayer::FBecomeProne()
  [ 51] CBaseEntity::Center()   (inherited)
  [ 52] CBaseEntity::EyePosition()   (inherited)
  [ 53] CBaseEntity::EarPosition()   (inherited)
  [ 54] CBasePlayer::BodyTarget(Vector const&)
  [ 55] CBasePlayer::Illumination()
  [ 56] CBaseEntity::FVisible(CBaseEntity*)   (inherited)
  [ 57] CBaseEntity::FVisible(Vector const&)   (inherited)
  [ 58] CBaseAnimating::HandleAnimEvent(MonsterEvent_s*)   (inherited)
  [ 59] CBaseMonster::ChangeYaw(int)   (inherited)
  [ 60] CBaseMonster::HasHumanGibs()   (inherited)
  [ 61] CBaseMonster::HasAlienGibs()   (inherited)
  [ 62] CBaseMonster::FadeMonster()   (inherited)
  [ 63] CBaseMonster::GibMonster()   (inherited)
  [ 64] CBaseMonster::GetDeathActivity()   (inherited)
  [ 65] CBaseMonster::BecomeDead()   (inherited)
  [ 66] CBasePlayer::ShouldFadeOnDeath()
  [ 67] CBaseMonster::IRelationship(CBaseEntity*)   (inherited)
  [ 68] CBaseMonster::PainSound()   (inherited)
  [ 69] CBasePlayer::ResetMaxSpeed()
  [ 70] CBaseMonster::ReportAIState()   (inherited)
  [ 71] CBaseMonster::MonsterInitDead()   (inherited)
  [ 72] CBaseMonster::Look(int)   (inherited)
  [ 73] CBaseMonster::BestVisibleEnemy()   (inherited)
  [ 74] CBaseMonster::FInViewCone(CBaseEntity*)   (inherited)
  [ 75] CBaseMonster::FInViewCone(Vector const*)   (inherited)
  [ 76] CBasePlayer::Jump()
  [ 77] CBasePlayer::Duck()
  [ 78] CBasePlayer::PreThink()
  [ 79] CBasePlayer::PostThink()
  [ 80] CBasePlayer::GetGunPosition()
  [ 81] CBasePlayer::IsBot()
  [ 82] CBasePlayer::UpdateClientData()
  [ 83] CBasePlayer::ImpulseCommands()
  [ 84] CBasePlayer::RoundRespawn()
  [ 85] CBasePlayer::GetAutoaimVector(float)
  [ 86] CBasePlayer::Blind(float, float, float, int)
  [ 87] CBasePlayer::OnTouchingWeapon(CWeaponBox*)
```
</details>

<details><summary><b>CBasePlayerWeapon — all 95 virtual functions (every weapon inherits these)</b></summary>

```
class CBasePlayerWeapon  (95 virtual functions, vtable +2CA33C)
  [  0] CBasePlayerWeapon::Spawn()
  [  1] CBaseEntity::Precache()   (inherited)
  [  2] CBaseEntity::Restart()   (inherited)
  [  3] CBaseDelay::KeyValue(KeyValueData_s*)   (inherited)
  [  4] CBasePlayerWeapon::Save(CSave&)
  [  5] CBasePlayerWeapon::Restore(CRestore&)
  [  6] CBaseEntity::ObjectCaps()   (inherited)
  [  7] CBaseEntity::Activate()   (inherited)
  [  8] CBasePlayerItem::SetObjectCollisionBox()   (inherited)
  [  9] CBaseEntity::Classify()   (inherited)
  [ 10] CBaseEntity::DeathNotice(entvars_s*)   (inherited)
  [ 11] CBaseEntity::TraceAttack(entvars_s*, float, Vector, TraceResult*, int)   (inherited)
  [ 12] CBaseEntity::TakeDamage(entvars_s*, entvars_s*, float, int)   (inherited)
  [ 13] CBaseEntity::TakeHealth(float, int)   (inherited)
  [ 14] CBaseEntity::Killed(entvars_s*, int)   (inherited)
  [ 15] CBaseEntity::BloodColor()   (inherited)
  [ 16] CBaseEntity::TraceBleed(float, Vector, TraceResult*, int)   (inherited)
  [ 17] CBaseEntity::IsTriggered(CBaseEntity*)   (inherited)
  [ 18] CBaseEntity::MyMonsterPointer()   (inherited)
  [ 19] CBaseEntity::MySquadMonsterPointer()   (inherited)
  [ 20] CBaseEntity::GetToggleState()   (inherited)
  [ 21] CBaseEntity::AddPoints(int, int)   (inherited)
  [ 22] CBaseEntity::AddPointsToTeam(int, int)   (inherited)
  [ 23] CBaseEntity::AddPlayerItem(CBasePlayerItem*)   (inherited)
  [ 24] CBaseEntity::RemovePlayerItem(CBasePlayerItem*)   (inherited)
  [ 25] CBaseEntity::GiveAmmo(int, char const*, int)   (inherited)
  [ 26] CBaseEntity::GetDelay()   (inherited)
  [ 27] CBaseEntity::IsMoving()   (inherited)
  [ 28] CBaseEntity::OverrideReset()   (inherited)
  [ 29] CBaseEntity::DamageDecal(int)   (inherited)
  [ 30] CBaseEntity::SetToggleState(int)   (inherited)
  [ 31] CBaseEntity::OnDestroy()   (inherited)
  [ 32] CBaseEntity::OnDestroy()   (inherited)
  [ 33] CBaseEntity::OnControls(entvars_s*)   (inherited)
  [ 34] CBaseEntity::IsSneaking()   (inherited)
  [ 35] CBaseEntity::IsAlive()   (inherited)
  [ 36] CBaseEntity::IsBSPModel()   (inherited)
  [ 37] CBaseEntity::ReflectGauss()   (inherited)
  [ 38] CBaseEntity::HasTarget(QString)   (inherited)
  [ 39] CBaseEntity::IsInWorld()   (inherited)
  [ 40] CBaseEntity::IsPlayer()   (inherited)
  [ 41] CBaseEntity::IsNetClient()   (inherited)
  [ 42] CBaseEntity::TeamID()   (inherited)
  [ 43] CBaseEntity::GetNextTarget()   (inherited)
  [ 44] CBaseEntity::Think()   (inherited)
  [ 45] CBaseEntity::Touch(CBaseEntity*)   (inherited)
  [ 46] CBaseEntity::Use(CBaseEntity*, CBaseEntity*, USE_TYPE, float)   (inherited)
  [ 47] CBaseEntity::Blocked(CBaseEntity*)   (inherited)
  [ 48] CBasePlayerItem::Respawn()   (inherited)
  [ 49] CBaseEntity::UpdateOwner()   (inherited)
  [ 50] CBaseEntity::FBecomeProne()   (inherited)
  [ 51] CBaseEntity::Center()   (inherited)
  [ 52] CBaseEntity::EyePosition()   (inherited)
  [ 53] CBaseEntity::EarPosition()   (inherited)
  [ 54] CBaseEntity::BodyTarget(Vector const&)   (inherited)
  [ 55] CBaseEntity::Illumination()   (inherited)
  [ 56] CBaseEntity::FVisible(CBaseEntity*)   (inherited)
  [ 57] CBaseEntity::FVisible(Vector const&)   (inherited)
  [ 58] CBaseAnimating::HandleAnimEvent(MonsterEvent_s*)   (inherited)
  [ 59] CBasePlayerWeapon::AddToPlayer(CBasePlayer*)
  [ 60] CBasePlayerWeapon::AddDuplicate(CBasePlayerItem*)
  [ 61] CBasePlayerItem::GetItemInfo(ItemInfo*)   (inherited)
  [ 62] CBasePlayerWeapon::CanDeploy()
  [ 63] CBasePlayerItem::CanDrop()   (inherited)
  [ 64] CBasePlayerItem::Deploy()   (inherited)
  [ 65] CBasePlayerWeapon::IsWeapon()
  [ 66] CBasePlayerItem::CanHolster()   (inherited)
  [ 67] CBasePlayerWeapon::Holster(int)
  [ 68] CBasePlayerWeapon::UpdateItemInfo()
  [ 69] CBasePlayerItem::ItemPreFrame()   (inherited)
  [ 70] CBasePlayerWeapon::ItemPostFrame()
  [ 71] CBasePlayerItem::Kill()   (inherited)
  [ 72] CBasePlayerItem::Kill()   (inherited)
  [ 73] CBasePlayerItem::AttachToPlayer(CBasePlayer*)   (inherited)
  [ 74] CBasePlayerWeapon::PrimaryAmmoIndex()
  [ 75] CBasePlayerWeapon::SecondaryAmmoIndex()
  [ 76] CBasePlayerWeapon::UpdateClientData(CBasePlayer*)
  [ 77] CBasePlayerWeapon::GetWeaponPtr()
  [ 78] CBasePlayerItem::GetMaxSpeed()   (inherited)
  [ 79] CBasePlayerItem::iItemSlot()   (inherited)
  [ 80] CBasePlayerWeapon::ExtractAmmo(CBasePlayerWeapon*)
  [ 81] CBasePlayerWeapon::ExtractClipAmmo(CBasePlayerWeapon*)
  [ 82] CBasePlayerWeapon::AddWeapon()
  [ 83] CBasePlayerWeapon::PlayEmptySound()
  [ 84] CBasePlayerWeapon::ResetEmptySound()
  [ 85] CBasePlayerWeapon::SendWeaponAnim(int, int)
  [ 86] CBasePlayerWeapon::IsUseable()
  [ 87] CBasePlayerWeapon::PrimaryAttack()
  [ 88] CBasePlayerWeapon::SecondaryAttack()
  [ 89] CBasePlayerWeapon::Reload()
  [ 90] CBasePlayerWeapon::WeaponIdle()
  [ 91] CBasePlayerWeapon::RetireWeapon()
  [ 92] CBasePlayerWeapon::ShouldWeaponIdle()
  [ 93] CBasePlayerWeapon::UseDecrement()
  [ 94] CBasePlayerWeapon::IsPistol()
```
</details>

<details><summary><b>CHalfLifeMultiplay — the game rules, 85 virtual functions</b></summary>

```
class CHalfLifeMultiplay  (85 virtual functions, vtable +2C31CC)
  [  0] CHalfLifeMultiplay::~CHalfLifeMultiplay()
  [  1] CHalfLifeMultiplay::~CHalfLifeMultiplay()
  [  2] CHalfLifeMultiplay::RefreshSkillData()
  [  3] CHalfLifeMultiplay::Think()
  [  4] CHalfLifeMultiplay::IsAllowedToSpawn(CBaseEntity*)
  [  5] CHalfLifeMultiplay::FAllowFlashlight()
  [  6] CHalfLifeMultiplay::FShouldSwitchWeapon(CBasePlayer*, CBasePlayerItem*)
  [  7] CHalfLifeMultiplay::GetNextBestWeapon(CBasePlayer*, CBasePlayerItem*)
  [  8] CHalfLifeMultiplay::IsMultiplayer()
  [  9] CHalfLifeMultiplay::IsMultiplayer()
  [ 10] CGameRules::IsTeamplay()   (inherited)
  [ 11] CHalfLifeMultiplay::IsCoOp()
  [ 12] CGameRules::GetGameDescription()   (inherited)
  [ 13] CHalfLifeMultiplay::ClientConnected(edict_s*, char const*, char const*, char*)
  [ 14] CHalfLifeMultiplay::InitHUD(CBasePlayer*)
  [ 15] CHalfLifeMultiplay::ClientDisconnected(edict_s*)
  [ 16] CHalfLifeMultiplay::UpdateGameMode(CBasePlayer*)
  [ 17] CHalfLifeMultiplay::FlPlayerFallDamage(CBasePlayer*)
  [ 18] CHalfLifeMultiplay::FPlayerCanTakeDamage(CBasePlayer*, CBaseEntity*)
  [ 19] CGameRules::ShouldAutoAim(CBasePlayer*, edict_s*)   (inherited)
  [ 20] CHalfLifeMultiplay::PlayerSpawn(CBasePlayer*)
  [ 21] CHalfLifeMultiplay::PlayerThink(CBasePlayer*)
  [ 22] CHalfLifeMultiplay::FPlayerCanRespawn(CBasePlayer*)
  [ 23] CHalfLifeMultiplay::FlPlayerSpawnTime(CBasePlayer*)
  [ 24] CHalfLifeMultiplay::GetPlayerSpawnSpot(CBasePlayer*)
  [ 25] CHalfLifeMultiplay::AllowAutoTargetCrosshair()
  [ 26] CHalfLifeMultiplay::ClientCommand_DeadOrAlive(CBasePlayer*, char const*)
  [ 27] CHalfLifeMultiplay::ClientCommand(CBasePlayer*, char const*)
  [ 28] CHalfLifeMultiplay::ClientUserInfoChanged(CBasePlayer*, char*)
  [ 29] CHalfLifeMultiplay::CanHaveItem(CBasePlayer*, CItem*)
  [ 30] CHalfLifeMultiplay::PlayerKilled(CBasePlayer*, entvars_s*, entvars_s*)
  [ 31] CHalfLifeMultiplay::DeathNotice(CBasePlayer*, entvars_s*, entvars_s*)
  [ 32] CHalfLifeMultiplay::CanHavePlayerItem(CBasePlayer*, CBasePlayerItem*)
  [ 33] CHalfLifeMultiplay::PlayerGotWeapon(CBasePlayer*, CBasePlayerItem*)
  [ 34] CHalfLifeMultiplay::WeaponShouldRespawn(CBasePlayerItem*)
  [ 35] CHalfLifeMultiplay::FlWeaponRespawnTime(CBasePlayerItem*)
  [ 36] CHalfLifeMultiplay::FlWeaponTryRespawn(CBasePlayerItem*)
  [ 37] CHalfLifeMultiplay::VecWeaponRespawnSpot(CBasePlayerItem*)
  [ 38] CHalfLifeMultiplay::CanHaveItem(CBasePlayer*, CItem*)
  [ 39] CHalfLifeMultiplay::PlayerGotWeapon_OrigFunc(CBasePlayer*, CBasePlayerItem*)
  [ 40] CHalfLifeMultiplay::ItemShouldRespawn(CItem*)
  [ 41] CHalfLifeMultiplay::FlItemRespawnTime(CItem*)
  [ 42] CHalfLifeMultiplay::VecItemRespawnSpot(CItem*)
  [ 43] CGameRules::CanHaveAmmo(CBasePlayer*, char const*, int)   (inherited)
  [ 44] CHalfLifeMultiplay::PlayerGotAmmo(CBasePlayer*, char*, int)
  [ 45] CHalfLifeMultiplay::AmmoShouldRespawn(CBasePlayerAmmo*)
  [ 46] CHalfLifeMultiplay::FlAmmoRespawnTime(CBasePlayerAmmo*)
  [ 47] CHalfLifeMultiplay::VecAmmoRespawnSpot(CBasePlayerAmmo*)
  [ 48] CHalfLifeMultiplay::FlHealthChargerRechargeTime()
  [ 49] CHalfLifeMultiplay::FlHEVChargerRechargeTime()
  [ 50] CHalfLifeMultiplay::DeadPlayerWeapons(CBasePlayer*)
  [ 51] CHalfLifeMultiplay::DeadPlayerAmmo(CBasePlayer*)
  [ 52] CHalfLifeMultiplay::GetTeamID(CBaseEntity*)
  [ 53] CHalfLifeMultiplay::PlayerRelationship(CBasePlayer*, CBaseEntity*)
  [ 54] CGameRules::GetTeamIndex(char const*)   (inherited)
  [ 55] CGameRules::GetIndexedTeamName(int)   (inherited)
  [ 56] CGameRules::IsValidTeam(char const*)   (inherited)
  [ 57] CHalfLifeMultiplay::ChangePlayerTeam(CBasePlayer*, char const*, int, int)
  [ 58] CGameRules::SetDefaultPlayerTeam(CBasePlayer*)   (inherited)
  [ 59] CHalfLifeMultiplay::PlayTextureSounds()
  [ 60] CHalfLifeMultiplay::AllowAutoTargetCrosshair()
  [ 61] CHalfLifeMultiplay::EndMultiplayerGame()
  [ 62] CGameRules::IsFreezePeriod()   (inherited)
  [ 63] CHalfLifeMultiplay::ServerDeactivate()
  [ 64] CHalfLifeMultiplay::CheckMapConditions()
  [ 65] CHalfLifeMultiplay::CleanUpMap()
  [ 66] CHalfLifeMultiplay::RestartRound()
  [ 67] CHalfLifeMultiplay::CheckWinConditions()
  [ 68] CHalfLifeMultiplay::RemoveGuns()
  [ 69] CHalfLifeMultiplay::GiveC4()
  [ 70] CHalfLifeMultiplay::ChangeLevel()
  [ 71] CHalfLifeMultiplay::GoToIntermission()
  [ 72] CHalfLifeMultiplay::InitializePlayerCounts(int&, int&, int&, int&)
  [ 73] CHalfLifeMultiplay::BalanceTeams()
  [ 74] CHalfLifeMultiplay::SwapAllPlayers()
  [ 75] CHalfLifeMultiplay::UpdateTeamScores()
  [ 76] CHalfLifeMultiplay::EndRoundMessage(char const*, ScenarioEventEndRound)
  [ 77] CHalfLifeMultiplay::SetAccountRules(RewardRules, int)
  [ 78] CHalfLifeMultiplay::GetAccountRules(RewardRules) const
  [ 79] CHalfLifeMultiplay::IsThereABomber()
  [ 80] CHalfLifeMultiplay::IsThereABomb()
  [ 81] CHalfLifeMultiplay::SelectDefaultTeam()
  [ 82] CHalfLifeMultiplay::HasRoundTimeExpired()
  [ 83] CHalfLifeMultiplay::IsBombPlanted()
  [ 84] CHalfLifeMultiplay::SendDeathMessage(CBaseEntity*, CBasePlayer*, CBasePlayer*, entvars_s*, char const*, int, int)
```
</details>

<details><summary><b>CBasePlayer — every member variable (L = Linux, W = Windows byte offset)</b></summary>

```
class CBasePlayer : CBaseMonster  (size L 2512, W 2492)
  L404   W384   int        random_seed                    int
  L408   W388   u16        m_usPlayerBleed                unsigned short
  L412   W392   ehandle    m_hObserverTarget              class EntityHandle<class CBasePlayer>
  L420   W400   float      m_flNextObserverInput          float
  L424   W404   int        m_iObserverWeapon              int
  L428   W408   int        m_iObserverC4State             int
  L432   W412   bool       m_bObserverHasDefuser          _Bool
  L436   W416   int        m_iObserverLastMode            int
  L440   W420   float      m_flFlinchTime                 float
  L444   W424   float      m_flAnimTime                   float
  L448   W428   bool       m_bHighDamage                  _Bool
  L452   W432   float      m_flVelocityModifier           float
  L456   W436   int        m_iLastZoom                    int
  L460   W440   bool       m_bResumeZoom                  _Bool
  L464   W444   float      m_flEjectBrass                 float
  L468   W448   int        m_iKevlar                      ArmorType
  L472   W452   bool       m_bNotKilled                   _Bool
  L476   W456   int        m_iTeam                        TeamName
  L480   W460   int        m_iAccount                     int
  L484   W464   bool       m_bHasPrimary                  _Bool
  L488   W468   float      m_flDeathThrowTime             float
  L492   W472   int        m_iThrowDirection              int
  L496   W476   float      m_flLastTalk                   float
  L500   W480   bool       m_bJustConnected               _Bool
  L501   W481   bool       m_bContextHelp                 _Bool
  L504   W484   int        m_iJoiningState                JoinState
  L508   W488   entity     m_pIntroCamera                 CBaseEntity *
  L512   W492   float      m_fIntroCamTime                float
  L516   W496   float      m_fLastMovement                float
  L520   W500   bool       m_bMissionBriefing             _Bool
  L521   W501   bool       m_bTeamChanged                 _Bool
  L524   W504   int        m_iModelName                   ModelName
  L528   W508   int        m_iTeamKills                   int
  L532   W512   int        m_iIgnoreGlobalChat            IgnoreChatMsg
  L536   W516   bool       m_bHasNightVision              _Bool
  L537   W517   bool       m_bNightVisionOn               _Bool
  L540   W520   vec        m_vRecentPath                  Vector[20]  [20]
  L780   W760   float      m_flIdleCheckTime              float
  L784   W764   float      m_flRadioTime                  float
  L788   W768   int        m_iRadioMessages               int
  L792   W772   bool       m_bIgnoreRadio                 _Bool
  L793   W773   bool       m_bHasC4                       _Bool
  L794   W774   bool       m_bHasDefuser                  _Bool
  L795   W775   bool       m_bKilledByBomb                _Bool
  L796   W776   vec        m_vBlastVector                 class Vector
  L808   W788   bool       m_bKilledByGrenade             _Bool
  L812   W792   struct:CHintMessageQueue m_hintMessageQueue             class CHintMessageQueue
  L836   W816   int        m_flDisplayHistory             int
  L840   W820   int        m_iMenu                        _Menu
  L844   W824   int        m_iChaseTarget                 int
  L848   W828   entity     m_pChaseTarget                 CBaseEntity *
  L852   W832   float      m_fCamSwitch                   float
  L856   W836   bool       m_bEscaped                     _Bool
  L857   W837   bool       m_bIsVIP                       _Bool
  L860   W840   float      m_tmNextRadarUpdate            float
  L864   W844   vec        m_vLastOrigin                  class Vector
  L876   W856   int        m_iCurrentKickVote             int
  L880   W860   float      m_flNextVoteTime               float
  L884   W864   bool       m_bJustKilledTeammate          _Bool
  L888   W868   int        m_iHostagesKilled              int
  L892   W872   int        m_iMapVote                     int
  L896   W876   bool       m_bCanShoot                    _Bool
  L900   W880   float      m_flLastFired                  float
  L904   W884   float      m_flLastAttackedTeammate       float
  L908   W888   bool       m_bHeadshotKilled              _Bool
  L909   W889   bool       m_bPunishedForTK               _Bool
  L910   W890   bool       m_bReceivesNoMoneyNextRound    _Bool
  L912   W892   int        m_iTimeCheckAllowed            int
  L916   W896   bool       m_bHasChangedName              _Bool
  L917   W897   chars      m_szNewName                    char[32]  [32]
  L949   W929   bool       m_bIsDefusing                  _Bool
  L952   W932   float      m_tmHandleSignals              float
  L956   W936   struct:CUnifiedSignals m_signals                      class CUnifiedSignals
  L964   W944   edict      m_pentCurBombTarget            edict_t *
  L968   W948   int        m_iPlayerSound                 int
  L972   W952   int        m_iTargetVolume                int
  L976   W956   int        m_iWeaponVolume                int
  L980   W960   int        m_iExtraSoundTypes             int
  L984   W964   int        m_iWeaponFlash                 int
  L988   W968   float      m_flStopExtraSoundTime         float
  L992   W972   float      m_flFlashLightTime             float
  L996   W976   int        m_iFlashBattery                int
  L1000  W980   int        m_afButtonLast                 int
  L1004  W984   int        m_afButtonPressed              int
  L1008  W988   int        m_afButtonReleased             int
  L1012  W992   edict      m_pentSndLast                  edict_t *
  L1016  W996   float      m_flSndRoomtype                float
  L1020  W1000  float      m_flSndRange                   float
  L1024  W1004  float      m_flFallVelocity               float
  L1028  W1008  int        m_rgItems                      int[4]  [4]
  L1044  W1024  int        m_fNewAmmo                     int
  L1048  W1028  uint       m_afPhysicsFlags               unsigned int
  L1052  W1032  float      m_fNextSuicideTime             float
  L1056  W1036  float      m_flTimeStepSound              float
  L1060  W1040  float      m_flTimeWeaponIdle             float
  L1064  W1044  float      m_flSwimTime                   float
  L1068  W1048  float      m_flDuckTime                   float
  L1072  W1052  float      m_flWallJumpTime               float
  L1076  W1056  float      m_flSuitUpdate                 float
  L1080  W1060  int        m_rgSuitPlayList               int[4]  [4]
  L1096  W1076  int        m_iSuitPlayNext                int
  L1100  W1080  int        m_rgiSuitNoRepeat              int[32]  [32]
  L1228  W1208  float      m_rgflSuitNoRepeatTime         float[32]  [32]
  L1356  W1336  int        m_lastDamageAmount             int
  L1360  W1340  float      m_tbdPrev                      float
  L1364  W1344  float      m_flgeigerRange                float
  L1368  W1348  float      m_flgeigerDelay                float
  L1372  W1352  int        m_igeigerRangePrev             int
  L1376  W1356  int        m_iStepLeft                    int
  L1380  W1360  chars      m_szTextureName                char[17]  [17]
  L1397  W1377  char       m_chTextureType                char
  L1400  W1380  int        m_idrowndmg                    int
  L1404  W1384  int        m_idrownrestored               int
  L1408  W1388  int        m_bitsHUDDamage                int
  L1412  W1392  int        m_fInitHUD                     BOOL
  L1416  W1396  int        m_fGameHUDInitialized          BOOL
  L1420  W1400  int        m_iTrain                       int
  L1424  W1404  int        m_fWeapon                      BOOL
  L1428  W1408  ehandle    m_pTank                        class EntityHandle<>
  L1436  W1416  float      m_fDeadTime                    float
  L1440  W1420  int        m_fNoPlayerSound               BOOL
  L1444  W1424  int        m_fLongJump                    BOOL
  L1448  W1428  float      m_tSneaking                    float
  L1452  W1432  int        m_iUpdateTime                  int
  L1456  W1436  int        m_iClientHealth                int
  L1460  W1440  int        m_iClientBattery               int
  L1464  W1444  int        m_iHideHUD                     int
  L1468  W1448  int        m_iClientHideHUD               int
  L1472  W1452  int        m_iFOV                         int
  L1476  W1456  int        m_iClientFOV                   int
  L1480  W1460  int        m_iNumSpawns                   int
  L1484  W1464  entity     m_pObserver                    CBaseEntity *
  L1488  W1468  entity     m_rgpPlayerItems               CBasePlayerItem *[6]  [6]
  L1512  W1492  entity     m_pActiveItem                  CBasePlayerItem *
  L1516  W1496  entity     m_pClientActiveItem            CBasePlayerItem *
  L1520  W1500  entity     m_pLastItem                    CBasePlayerItem *
  L1524  W1504  int        m_rgAmmo                       int[32]  [32]
  L1652  W1632  int        m_rgAmmoLast                   int[32]  [32]
  L1780  W1760  vec        m_vecAutoAim                   class Vector
  L1792  W1772  int        m_fOnTarget                    BOOL
  L1796  W1776  int        m_iDeaths                      int
  L1800  W1780  int        m_izSBarState                  int[4]  [4]
  L1816  W1796  float      m_flNextSBarUpdateTime         float
  L1820  W1800  float      m_flStatusBarDisappearDelay    float
  L1824  W1804  chars      m_SbarString0                  char[128]  [128]
  L1952  W1932  int        m_lastx                        int
  L1956  W1936  int        m_lasty                        int
  L1960  W1940  int        m_nCustomSprayFrames           int
  L1964  W1944  float      m_flNextDecalTime              float
  L1968  W1948  chars      m_szTeamName                   char[16]  [16]
  L1984  W1964  int        m_modelIndexPlayer             int
  L1988  W1968  chars      m_szAnimExtention              char[32]  [32]
  L2020  W2000  int        m_iGaitsequence                int
  L2024  W2004  float      m_flGaitframe                  float
  L2028  W2008  float      m_flGaityaw                    float
  L2032  W2012  vec        m_prevgaitorigin               class Vector
  L2044  W2024  float      m_flPitch                      float
  L2048  W2028  float      m_flYaw                        float
  L2052  W2032  float      m_flGaitMovement               float
  L2056  W2036  int        m_iAutoWepSwitch               int
  L2060  W2040  bool       m_bVGUIMenus                   _Bool
  L2061  W2041  bool       m_bShowHints                   _Bool
  L2062  W2042  bool       m_bShieldDrawn                 _Bool
  L2063  W2043  bool       m_bOwnsShield                  _Bool
  L2064  W2044  bool       m_bWasFollowing                _Bool
  L2068  W2048  float      m_flNextFollowTime             float
  L2072  W2052  float      m_flYawModifier                float
  L2076  W2056  float      m_blindUntilTime               float
  L2080  W2060  float      m_blindStartTime               float
  L2084  W2064  float      m_blindHoldTime                float
  L2088  W2068  float      m_blindFadeTime                float
  L2092  W2072  int        m_blindAlpha                   int
  L2096  W2076  float      m_allowAutoFollowTime          float
  L2100  W2080  chars      m_autoBuyString                char[256]  [256]
  L2356  W2336  string     m_rebuyString                  char *
  L2360  W2340  struct:RebuyStruct m_rebuyStruct                  struct RebuyStruct
  L2400  W2380  bool       m_bIsInRebuy                   _Bool
  L2404  W2384  float      m_flLastUpdateTime             float
  L2408  W2388  chars      m_lastLocation                 char[32]  [32]
  L2440  W2420  float      m_progressStart                float
  L2444  W2424  float      m_progressEnd                  float
  L2448  W2428  bool       m_bObserverAutoDirector        _Bool
  L2449  W2429  bool       m_canSwitchObserverModes       _Bool
  L2452  W2432  float      m_heartBeatTime                float
  L2456  W2436  float      m_intenseTimestamp             float
  L2460  W2440  float      m_silentTimestamp              float
  L2464  W2444  int        m_musicState                   MusicState
  L2468  W2448  float      m_flLastCommandTime            float[8]  [8]
  L2500  W2480  int        m_iLastAccount                 int
  L2504  W2484  int        m_iLastClientHealth            int
  L2508  W2488  float      m_tmNextAccountHealthUpdate    float

class CBaseMonster : CBaseToggle  (size L 404, W 384)
  L312   W292   int        m_Activity                     Activity
  L316   W296   int        m_IdealActivity                Activity
  L320   W300   int        m_LastHitGroup                 int
  L324   W304   int        m_bitsDamageType               int
  L328   W308   byte       m_rgbTimeBasedDamage           byte[8]  [8]
  L336   W316   int        m_MonsterState                 MONSTERSTATE
  L340   W320   int        m_IdealMonsterState            MONSTERSTATE
  L344   W324   int        m_afConditions                 int
  L348   W328   int        m_afMemory                     int
  L352   W332   float      m_flNextAttack                 float
  L356   W336   ehandle    m_hEnemy                       class EntityHandle<>
  L364   W344   ehandle    m_hTargetEnt                   class EntityHandle<>
  L372   W352   float      m_flFieldOfView                float
  L376   W356   int        m_bloodColor                   int
  L380   W360   vec        m_HackedGunPos                 class Vector
  L392   W372   vec        m_vecEnemyLKP                  class Vector
```
</details>

<details><summary><b>Windows (mp.dll): CBasePlayer with addresses and signatures — first 30 slots</b></summary>

```
SUMMARY: 754 classes with vtables (RTTI), 21589 virtual slots (20217 named from Linux), 128 functions found by xref, 205 entity classnames, 1753 signatures (412 functions without a unique one)

class CBasePlayer  (88 virtual functions, vtable +1533F0)
  [  0] CBasePlayer::Spawn()   +0807E0   sig "64 89 0D ?? ?? ?? ?? 59 5E 8B 4D F0 33 CD E8 ?? ?? ?? ?? 8B E5 5D C3 55 8B EC 83 EC 20 @-137"
  [  1] CBasePlayer::Precache()   +0816D0   sig "64 89 0D ?? ?? ?? ?? 59 5E 8B 4D F0 33 CD E8 ?? ?? ?? ?? 8B E5 5D C3 56 8B F1 ?? ?? ?? ?? ?? E8 ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? D9 9E 40 05 00 00 @-137"
  [  2] CBaseEntity::Restart()   (inherited)   +002500   sig "?? ?? ?? ?? ?? E9 ?? ?? ?? ?? CC CC CC CC CC CC 55 8B EC 56 8B F1 ?? ?? ?? ?? ?? E8 ?? ?? ?? ?? 8B 46 1C"
  [  3] CBaseMonster::KeyValue(KeyValueData_s*)   (inherited)   +010F20   sig "E8 ?? ?? ?? ?? FF 75 08 8B CE E8 ?? ?? ?? ?? 5E 5D C2 04 00 CC 55 8B EC 56 @-11"
  [  4] CBasePlayer::Save(CSave&)   +0817E0   sig "FF 75 08 8B CE E8 ?? ?? ?? ?? 85 C0 75 05 5E 5D C2 04 00 8B 4D 08 6A 28 @-16"
  [  5] CBasePlayer::Restore(CRestore&)   +0818C0   sig "55 8B EC 83 EC 1C 56 8B F1 ?? ?? ?? ?? ?? 57"
  [  6] CBasePlayer::ObjectCaps()   +07E300   sig "E8 ?? ?? ?? ?? 56 ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? E8 ?? ?? ?? ?? 5E C3 CC 56 8B F1 ?? ?? ?? ?? ?? E8 ?? ?? ?? ?? 56 @-8"
  [  7] CBaseEntity::Activate()   (inherited)   +002500   sig "?? ?? ?? ?? ?? E9 ?? ?? ?? ?? CC CC CC CC CC CC 55 8B EC 56 8B F1 ?? ?? ?? ?? ?? E8 ?? ?? ?? ?? 8B 46 1C"
  [  8] CBaseEntity::SetObjectCollisionBox()   (inherited)   +02A8C0   sig "56 8B F1 ?? ?? ?? ?? ?? E8 ?? ?? ?? ?? 8B 4E 04 5E E9 ?? ?? ?? ?? CC CC CC CC CC CC CC CC CC CC 55 8B EC 56 8B F1 ?? ?? ?? ?? ?? E8 ?? ?? ?? ?? 8B 55 08"
  [  9] CBasePlayer::Classify()   +07E320   sig "E8 ?? ?? ?? ?? 56 ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? E8 ?? ?? ?? ?? 5E C3 CC ?? ?? ?? ?? ?? E8 @-8"
  [ 10] CBaseEntity::DeathNotice(entvars_s*)   (inherited)   +0026D0   sig "?? ?? ?? ?? ?? E8 ?? ?? ?? ?? C2 04 00 CC CC CC 56"
  [ 11] CBasePlayer::TraceAttack(entvars_s*, float, Vector, TraceResult*, int)   +0754D0   sig "55 8B EC 6A FF ?? ?? ?? ?? ?? 64 A1 ?? ?? ?? ?? 50 83 EC 1C ?? ?? ?? ?? ?? 33 C5 89 45 F0 53 56 57 50 8D 45 F4 64 A3 ?? ?? ?? ?? 8B F1 8B 7D 08 ?? ?? ?? ?? ?? 8B 5D 1C"
  [ 12] CBasePlayer::TakeDamage(entvars_s*, entvars_s*, float, int)   +075C30   sig "55 8B EC 6A FF ?? ?? ?? ?? ?? 64 A1 ?? ?? ?? ?? 50 83 EC 1C ?? ?? ?? ?? ?? 33 C5 89 45 F0 53 56 57 50 8D 45 F4 64 A3 ?? ?? ?? ?? 8B F1 8B 7D 08 ?? ?? ?? ?? ?? 8B 5D 0C E8 ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? C7 45 FC 01 00 00 00 ?? ?? ?? ?? ?? 85 C0 74 2E"
  [ 13] CBasePlayer::TakeHealth(float, int)   +0753D0   sig "55 8B EC 6A FF ?? ?? ?? ?? ?? 64 A1 ?? ?? ?? ?? 50 83 EC 1C ?? ?? ?? ?? ?? 33 C5 89 45 F0 56 50 8D 45 F4 64 A3 ?? ?? ?? ?? 8B F1 ?? ?? ?? ?? ?? E8 ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? C7 45 FC 01 00 00 00 ?? ?? ?? ?? ?? 85 C0 74 31"
  [ 14] CBasePlayer::Killed(entvars_s*, int)   +078C30   sig "55 8B EC 6A FF ?? ?? ?? ?? ?? 64 A1 ?? ?? ?? ?? 50 83 EC 1C ?? ?? ?? ?? ?? 33 C5 89 45 F0 56 57 50 8D 45 F4 64 A3 ?? ?? ?? ?? 8B F1 8B 7D 08 ?? ?? ?? ?? ?? E8 ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? C7 45 FC 01 00 00 00 ?? ?? ?? ?? ?? 85 C0 74 29"
  [ 15] CBaseMonster::BloodColor()   (inherited)   +005570   sig "56 8B F1 ?? ?? ?? ?? ?? E8 ?? ?? ?? ?? 8B 86 64 01 00 00"
  [ 16] CBaseEntity::TraceBleed(float, Vector, TraceResult*, int)   (inherited)   +02CE20   sig "55 8B EC 83 E4 F8 83 EC 5C ?? ?? ?? ?? ?? 33 C4 89 44 24 58 53 8B 5D 18"
  [ 17] CBaseEntity::IsTriggered(CBaseEntity*)   (inherited)   +002760   sig "?? ?? ?? ?? ?? E8 ?? ?? ?? ?? B8 01 00 00 00 C2 04 00 CC CC CC CC CC CC CC CC CC CC CC CC CC CC ?? ?? ?? ?? ?? E8 ?? ?? ?? ?? 83 C8 FF C3"
  [ 18] CBaseEntity::MyMonsterPointer()   (inherited)   +0024F0   sig "?? ?? ?? ?? ?? E8 ?? ?? ?? ?? 33 C0 C3 CC CC CC ?? ?? ?? ?? ?? E9 ?? ?? ?? ?? CC CC CC CC CC CC 55"
  [ 19] CBaseEntity::MySquadMonsterPointer()   (inherited)   +0024F0   sig "?? ?? ?? ?? ?? E8 ?? ?? ?? ?? 33 C0 C3 CC CC CC ?? ?? ?? ?? ?? E9 ?? ?? ?? ?? CC CC CC CC CC CC 55"
  [ 20] CBaseToggle::GetToggleState()   (inherited)   +005550   sig "56 8B F1 ?? ?? ?? ?? ?? E8 ?? ?? ?? ?? 8B 86 A4 00 00 00 5E C3"
  [ 21] CBasePlayer::AddPoints(int, int)   +07E350   sig "59 5E 8B 4D F0 33 CD E8 ?? ?? ?? ?? 8B E5 5D C2 08 00 CC CC 55 8B EC 56 8B F1 ?? ?? ?? ?? ?? E8 ?? ?? ?? ?? 8B 55 08 @-156"
  [ 22] CBasePlayer::AddPointsToTeam(int, int)   +07E4F0   sig "59 5E 8B 4D F0 33 CD E8 ?? ?? ?? ?? 8B E5 5D C2 08 00 CC CC 55 8B EC 51 @-156"
  [ 23] CBasePlayer::AddPlayerItem(CBasePlayerItem*)   +084670   sig "?? ?? ?? ?? ?? 56 ?? ?? ?? ?? ?? E8 ?? ?? ?? ?? 5E 5D C2 04 00 CC CC CC CC CC CC CC CC 55 8B EC 51 @-19"
  [ 24] CBasePlayer::RemovePlayerItem(CBasePlayerItem*)   +084870   sig "?? ?? ?? ?? ?? 56 ?? ?? ?? ?? ?? E8 ?? ?? ?? ?? 5E 5D C2 04 00 CC CC CC CC CC CC CC CC 55 8B EC 56 @-19"
  [ 25] CBasePlayer::GiveAmmo(int, char const*, int)   +0849B0   sig "55 8B EC 6A FF ?? ?? ?? ?? ?? 64 A1 ?? ?? ?? ?? 50 83 EC 1C ?? ?? ?? ?? ?? 33 C5 89 45 F0 56 57 50 8D 45 F4 64 A3 ?? ?? ?? ?? 8B F1 8B 7D 0C ?? ?? ?? ?? ?? E8 ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? C7 45 FC 01 00 00 00"
  [ 26] CBaseToggle::GetDelay()   (inherited)   +005530   sig "56 8B F1 ?? ?? ?? ?? ?? E8 ?? ?? ?? ?? D9 86 B0 00 00 00 5E"
  [ 27] CBaseEntity::IsMoving()   (inherited)   +0026E0   sig "56 8B F1 ?? ?? ?? ?? ?? E8 ?? ?? ?? ?? 8B 4E 04 5E D9 41 20"
  [ 28] CBaseEntity::OverrideReset()   (inherited)   +002500   sig "?? ?? ?? ?? ?? E9 ?? ?? ?? ?? CC CC CC CC CC CC 55 8B EC 56 8B F1 ?? ?? ?? ?? ?? E8 ?? ?? ?? ?? 8B 46 1C"
  ... (59 more in the file)
```
</details>

<details><summary><b>Non-virtual functions with a portable xref (first 90 of 142)</b></summary>

```
  +21B660  AbstractHookChainRegistry::addHook(void*, int)   xref "addHook"
  +1B28E0  BotChatterInterface::BombsiteClear(int)   xref "BombsiteClear"
  +1B34D0  BotChatterInterface::CelebrateWin()   xref "WonRoundQuickly"
  +1B2A90  BotChatterInterface::FoundPlantedBomb(int)   xref "PlantedBombPlace"
  +1B4290  BotChatterInterface::FriendlyFire()   xref "FriendlyFire"
  +1B1430  BotChatterInterface::HeardNoise(Vector const*)   xref "HeardNoise"
  +1B3EE0  BotChatterInterface::HostageDown()   xref "HostageDown"
  +1B3B30  BotChatterInterface::HostagesBeingTaken()   xref "HostagesBeingTaken"
  +1B3C60  BotChatterInterface::HostagesTaken()   xref "HostagesTaken"
  +1B4150  BotChatterInterface::KilledFriend()   xref "KilledFriend"
  +1B15C0  BotChatterInterface::KilledMyEnemy(int)   xref "KilledMyEnemy"
  +1B1D00  BotChatterInterface::PlantingTheBomb(unsigned int)   xref "PlantingBomb"
  +1B05E0  BotChatterInterface::ReportIn()   xref "RequestReport"
  +1B0710  BotChatterInterface::ReportingIn()   xref "InCombat"
  +1B27A0  BotChatterInterface::RequestBombLocation()   xref "WhereIsTheBomb"
  +1B2C50  BotChatterInterface::Scared()   xref "ScaredEmote"
  +1B2010  BotChatterInterface::SpottedBomber(CBasePlayer*)   xref "SpottedBomber"
  +1B22B0  BotChatterInterface::SpottedLooseBomb(CBaseEntity*)   xref "SpottedLooseBomb"
  +1B0320  BotChatterInterface::SpottedSniper()   xref "SniperWarning"
  +1B1E70  BotChatterInterface::TheyPickedUpTheBomb()   xref "TheyPickedUpTheBomb"
  +1B4970  BotPhraseManager::Initialize(char const*, int)   xref "BaseDir"
  +1F4850  BotProfileManager::Init(char const*, unsigned int*)   xref "models/player//.mdl"
  +144C40  CBasePlayer::CanPlayerBuy(bool)   xref "mp_buytime"
  +13A390  CBasePlayer::DropIdlePlayer_OrigFunc(char const*)   xref "#Game_idle_kick"
  +153FD0  CBasePlayer::DropPlayerItem_OrigFunc(char const*)   xref "#Weapon_Cannot_Be_Dropped"
  +145700  CBasePlayer::EntSelectSpawnPoint_OrigFunc()   xref "info_player_coop"
  +144A50  CBasePlayer::HostageUsed()   xref "#Hint_use_hostage_to_stop_him"
  +156F70  CBasePlayer::ImpulseCommands_OrigFunc()   xref "decalfrequency"
  +14FF30  CBasePlayer::Killed_OrigFunc(entvars_s*, int)   xref "#Hint_cannot_play_because_tk"
  +12E060  CBasePlayer::Observer_SetMode_OrigFunc(int)   xref "#Spec_Mode%i"
  +14E9B0  CBasePlayer::PreThink_OrigFunc()   xref "Player idle"
  +154620  CBasePlayer::Radio_OrigFunc(char const*, char const*, short, bool)   xref "#Game_radio_location"
  +14CE50  CBasePlayer::Rebuy()   xref "primaryWeapon"
  +148DE0  CBasePlayer::SendHostageIcons()   xref "hostage%d"
  +149000  CBasePlayer::SendWeatherInfo()   xref "env_rain"
  +138E60  CBasePlayer::SetClientUserInfoName_OrigFunc(char*, char*)   xref "#Name_change_at_respawn"
  +14BCE0  CBasePlayer::SetPrefsFromUserinfo(char*)   xref "_vgui_menus"
  +151DD0  CBasePlayer::Spawn_OrigFunc()   xref "#Hint_you_are_the_vip"
  +151490  CBasePlayer::SwitchTeam_OrigFunc()   xref "#Game_join_ct_auto"
  +154C70  CBasePlayer::TakeDamage_OrigFunc(entvars_s*, entvars_s*, float&, int)   xref "#Hint_try_not_to_injure_teammates"
  +152CD0  CBasePlayer::UpdateClientData_OrigFunc()   xref "env_fog"
  +13EB60  CBasePlayer::UpdateStatusBar_OrigFunc()   xref "#Hint_spotted_a_friend"
  +169440  CBaseTrigger::CounterUse(CBaseEntity*, CBaseEntity*, USE_TYPE, float)   xref "Only 1 more to go..."
  +169270  CBaseTrigger::MultiTouch(CBaseEntity*)   xref "func_pushable"
  +1F29C0  CBot::PrintIfWatched(char*, ...) const   xref "(NULL pev)"
  +1D11E0  CCSBot::SilencerCheck()   xref "Unequipping"
  +1B8640  CCSBot::StartLearnProcess()   xref "#CZero_LearningMap"
  +1D0980  CCSBot::ThrowGrenade(Vector const*)   xref "GrenadeThrow"
  +1B99A0  CCSBot::UpdateAnalyzeBetaProcess()   xref "#CZero_AnalyzingApproachPoints"
  +1CD580  CCSBot::UpdateLookAround(bool)   xref "Last Enemy Position"
  +1C65D0  CCSBot::UpdatePathMovement(bool)   xref "/__w/ReGameDLL_CS/ReGameDLL_CS/regamedll/dlls/bot/cs_bot_pathfind.cpp"
  +1B9BA0  CCSBot::UpdateSaveProcess()   xref "Navigation file '%s' saved."
  +1BC190  CCSBotManager::CCSBotManager()   xref "MissionPacks/BotPackList.db"
  +1BC190  CCSBotManager::CCSBotManager()   xref "MissionPacks/BotPackList.db"
  +17A980  CCSTutor::ReadTutorMessageFile()   xref "TutorMessage"
  +16F3C0  CChangeLevel::ChangeList(LEVELLIST*, int)   xref "Too many entities across a transition!"
  +168D50  CEscapeZone::EscapeTouch(CBaseEntity*)   xref "#Terrorist_Escaped"
  +11D610  CFuncMortarField::FieldUse(CBaseEntity*, CBaseEntity*, USE_TYPE, float)   xref "monster_mortar"
  +10A780  CFuncTank::ControllerPostFrame()   xref "Assertion Failed: m_pController != nullptr"
  +10D5D0  CGameRules::CGameRules()   xref "Condition Zero"
  +10D5D0  CGameRules::CGameRules()   xref "Condition Zero"
  +114980  CGib::SpawnStickyGibs(entvars_s*, Vector, int)   xref "models/stickygib.mdl"
  +10F730  CGrenade::DefuseBombStart_OrigFunc(CBasePlayer*)   xref "#Defusing_Bomb_With_Defuse_Kit"
  +124EF0  CHalfLifeMultiplay::AddToVIPQueue(CBasePlayer*)   xref "#Game_in_position"
  +12C530  CHalfLifeMultiplay::CHalfLifeMultiplay()   xref "cl_himodels"
  +12C530  CHalfLifeMultiplay::CHalfLifeMultiplay()   xref "cl_himodels"
  +127E70  CHalfLifeMultiplay::ChangeLevel_OrigFunc()   xref "de_dust"
  +11ED40  CHalfLifeMultiplay::CheckMapConditions_OrigFunc()   xref "func_buyzone"
  +11EEF0  CHalfLifeMultiplay::CleanUpMap_OrigFunc()   xref "cycler_sprite"
  +12B530  CHalfLifeMultiplay::DisplayMaps(CBasePlayer*, int)   xref "#Votes"
  +129310  CHalfLifeMultiplay::GetRarityOfKill(CBaseEntity*, CBasePlayer*, CBasePlayer*, char const*, bool)   xref "Assertion Failed: iAttackerEntityIndex > 0 && iAttackerEntityIndex <= MAX_CLIENTS"
  +127180  CHalfLifeMultiplay::Hostage_NotRescued(float)   xref "#Hostages_Not_Rescued"
  +124530  CHalfLifeMultiplay::Hostage_Rescue(float)   xref "#All_Hostages_Rescued"
  +123270  CHalfLifeMultiplay::NeededPlayersCheck()   xref "#Game_scoring"
  +11F230  CHalfLifeMultiplay::OnRoundFreezeEnd()   xref "%!MRAD_MOVEOUT"
  +12ADC0  CHalfLifeMultiplay::PlayerKilled_OrigFunc(CBasePlayer*, entvars_s*, entvars_s*)   xref "#Killed_Teammate"
  +123840  CHalfLifeMultiplay::Prison_Escaped(float)   xref "#Terrorists_Escaped"
  +123A30  CHalfLifeMultiplay::Prison_Neutralized(float)   xref "#Escaping_Terrorists_Neutralized"
  +125AC0  CHalfLifeMultiplay::Prison_NotEscaped(float)   xref "#Terrorists_Not_Escaped"
  +123930  CHalfLifeMultiplay::Prison_PreventEscape(float)   xref "#CTs_PreventEscape"
  +12B830  CHalfLifeMultiplay::ProcessMapVote(CBasePlayer*, int)   xref "mp_mapvoteratio"
  +122F50  CHalfLifeMultiplay::ReadMultiplayCvars()   xref "mp_limitteams"
  +126190  CHalfLifeMultiplay::RestartRoundCheck(float)   xref "SECONDS"
  +12BA20  CHalfLifeMultiplay::RestartRound_OrigFunc()   xref "#Auto_Team_Balance_Next_Round"
  +1240A0  CHalfLifeMultiplay::Round_Cts(float)   xref "#CTs_Win"
  +124180  CHalfLifeMultiplay::Round_Ts(float)   xref "#Terrorists_Win"
  +128530  CHalfLifeMultiplay::SendMOTDToClient(edict_s*)   xref "motdfile"
  +123D50  CHalfLifeMultiplay::Target_Bombed(float)   xref "#Target_Bombed"
  +123E30  CHalfLifeMultiplay::Target_Defused(float)   xref "#Bomb_Defused"
  +1270A0  CHalfLifeMultiplay::Target_Saved(float)   xref "#Target_Saved"
  ... (52 more in the file)
```
</details>

<details><summary><b>Every entity classname (205)</b></summary>

```
  ambient_generic             ammo_338magnum              ammo_357sig                 ammo_45acp                  
  ammo_50ae                   ammo_556nato                ammo_556natobox             ammo_57mm                   
  ammo_762nato                ammo_9mm                    ammo_buckshot               armoury_entity              
  beam                        bodyque                     bot                         button_target               
  cycler                      cycler_prdroid              cycler_sprite               cycler_weapon               
  cycler_wreckage             env_beam                    env_beverage                env_blood                   
  env_bombglow                env_bubbles                 env_debris                  env_explosion               
  env_fade                    env_fog                     env_funnel                  env_global                  
  env_glow                    env_laser                   env_lightning               env_message                 
  env_rain                    env_render                  env_shake                   env_shooter                 
  env_snow                    env_sound                   env_spark                   env_sprite                  
  fireanddie                  func_bomb_target            func_breakable              func_button                 
  func_buyzone                func_conveyor               func_door                   func_door_rotating          
  func_escapezone             func_friction               func_grencatch              func_guntarget              
  func_healthcharger          func_hostage_rescue         func_illusionary            func_ladder                 
  func_monsterclip            func_mortar_field           func_pendulum               func_plat                   
  func_platrot                func_pushable               func_rain                   func_recharge               
  func_rot_button             func_rotating               func_snow                   func_tank                   
  func_tankcontrols           func_tanklaser              func_tankmortar             func_tankrocket             
  func_trackautochange        func_trackchange            func_tracktrain             func_train                  
  func_traincontrols          func_vehicle                func_vehiclecontrols        func_vip_safetyzone         
  func_wall                   func_wall_toggle            func_water                  func_weaponcheck            
  game_counter                game_counter_set            game_end                    game_player_equip           
  game_player_hurt            game_player_team            game_score                  game_team_master            
  game_team_set               game_text                   game_zone_player            gib                         
  gibshooter                  grenade                     hostage_entity              info_bomb_target            
  info_hostage_rescue         info_intermission           info_landmark               info_map_parameters         
  info_null                   info_player_deathmatch      info_player_start           info_spawn_point            
  info_target                 info_teleport_destination   info_vip_start              infodecal                   
  item_airbox                 item_airtank                item_antidote               item_assaultsuit            
  item_battery                item_healthkit              item_kevlar                 item_longjump               
  item_security               item_sodacan                item_suit                   item_thighpack              
  light                       light_environment           light_spot                  momentary_door              
  momentary_rot_button        monster_hevsuit_dead        monster_mortar              monster_scientist           
  multi_manager               multisource                 path_corner                 path_track                  
  player                      player_loadsaved            player_weaponstrip          point_clientcommand         
  point_servercommand         soundent                    spark_shower                speaker                     
  target_cdaudio              test_effect                 trigger                     trigger_auto                
  trigger_autosave            trigger_camera              trigger_cdaudio             trigger_changelevel         
  trigger_changetarget        trigger_counter             trigger_endsection          trigger_gravity             
  trigger_hurt                trigger_monsterjump         trigger_multiple            trigger_once                
  trigger_push                trigger_random              trigger_random_time         trigger_random_unique       
  trigger_relay               trigger_setorigin           trigger_teleport            trigger_transition          
  weapon_ak47                 weapon_aug                  weapon_awp                  weapon_c4                   
  weapon_deagle               weapon_elite                weapon_famas                weapon_fiveseven            
  weapon_flashbang            weapon_g3sg1                weapon_galil                weapon_glock18              
  weapon_hegrenade            weapon_knife                weapon_m249                 weapon_m3                   
  weapon_m4a1                 weapon_mac10                weapon_mp5navy              weapon_p228                 
  weapon_p90                  weapon_scout                weapon_sg550                weapon_sg552                
  weapon_shield               weapon_smokegrenade         weapon_tmp                  weapon_ump45                
  weapon_usp                  weapon_xm1014               weaponbox                   world_items                 
  worldspawn                  
```
</details>

---
Everything else (652 classes, 2,435 functions, 1,805 fields, the engine table) is in the files. Post below what you build with it, or a class you want explained.
