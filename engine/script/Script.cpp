#include "Script.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

extern "C" {
#include "lua.h"
#include "lauxlib.h"
#include "lualib.h"
}

#include "../platform/Platform.h"
#include "../render/Model.h"
#include "../render/Renderer.h"
#include "../scene/Scene.h"

namespace nawah {

namespace {

// One script host drives one lua_State, so a file-scope pointer is honest here
// and keeps the binding functions plain C functions.
ScriptHost::Context* g_context = nullptr;

int l_print(lua_State* L) {
    const int count = lua_gettop(L);
    std::string line;
    for (int i = 1; i <= count; ++i) {
        const char* text = luaL_tolstring(L, i, nullptr);
        if (i > 1) line += "\t";
        line += text != nullptr ? text : "?";
        lua_pop(L, 1);
    }
    std::fprintf(stderr, "lua: %s\n", line.c_str());
    return 0;
}

int l_time_now(lua_State* L) {
    lua_pushnumber(L, g_context != nullptr ? g_context->time : 0.0);
    return 1;
}

int l_time_delta(lua_State* L) {
    lua_pushnumber(L, g_context != nullptr ? g_context->delta : 0.0);
    return 1;
}

int l_camera_get(lua_State* L) {
    const Vec3 p = g_context->scene->GetCamera().Position();
    lua_pushnumber(L, p.x);
    lua_pushnumber(L, p.y);
    lua_pushnumber(L, p.z);
    return 3;
}

int l_camera_set(lua_State* L) {
    const float x = static_cast<float>(luaL_checknumber(L, 1));
    const float y = static_cast<float>(luaL_checknumber(L, 2));
    const float z = static_cast<float>(luaL_checknumber(L, 3));
    g_context->scene->GetCamera().SetPosition(Vec3(x, y, z));
    return 0;
}

int l_camera_look_at(lua_State* L) {
    const float x = static_cast<float>(luaL_checknumber(L, 1));
    const float y = static_cast<float>(luaL_checknumber(L, 2));
    const float z = static_cast<float>(luaL_checknumber(L, 3));
    g_context->scene->GetCamera().LookAt(Vec3(x, y, z));
    return 0;
}

int l_camera_fov(lua_State* L) {
    if (lua_gettop(L) >= 1) {
        g_context->scene->GetCamera().SetFovDegrees(static_cast<float>(luaL_checknumber(L, 1)));
        return 0;
    }
    lua_pushnumber(L, g_context->scene->GetCamera().FovY() * 180.0f / kPi);
    return 1;
}

int l_camera_move(lua_State* L) {
    const float forward = static_cast<float>(luaL_checknumber(L, 1));
    const float right = static_cast<float>(luaL_checknumber(L, 2));
    const float up = lua_gettop(L) >= 3 ? static_cast<float>(luaL_checknumber(L, 3)) : 0.0f;
    const float dt = static_cast<float>(g_context->delta);
    g_context->scene->GetCamera().Move(forward, right, up, dt, false);
    return 0;
}

int l_camera_look(lua_State* L) {
    const float dx = static_cast<float>(luaL_checknumber(L, 1));
    const float dy = static_cast<float>(luaL_checknumber(L, 2));
    g_context->scene->GetCamera().ApplyLook(dx, dy);
    return 0;
}

int l_input_forward(lua_State* L) { lua_pushnumber(L, g_context->input->moveForward); return 1; }
int l_input_right(lua_State* L)   { lua_pushnumber(L, g_context->input->moveRight); return 1; }
int l_input_up(lua_State* L)      { lua_pushnumber(L, g_context->input->moveUp); return 1; }
int l_input_sprint(lua_State* L)  { lua_pushboolean(L, g_context->input->sprint); return 1; }
int l_input_look_x(lua_State* L)  { lua_pushnumber(L, g_context->input->lookDeltaX); return 1; }
int l_input_look_y(lua_State* L)  { lua_pushnumber(L, g_context->input->lookDeltaY); return 1; }

int l_scene_name(lua_State* L) {
    lua_pushstring(L, g_context->scene->Name().c_str());
    return 1;
}

int l_scene_stats(lua_State* L) {
    lua_newtable(L);
    if (g_context->model != nullptr) {
        lua_pushinteger(L, g_context->model->TriangleCount()); lua_setfield(L, -2, "triangles");
        lua_pushinteger(L, g_context->model->VertexCount());   lua_setfield(L, -2, "vertices");
        lua_pushinteger(L, g_context->model->TextureCount());  lua_setfield(L, -2, "textures");
        lua_pushinteger(L, g_context->model->DrawCount());     lua_setfield(L, -2, "draws");
    }
    if (g_context->renderer != nullptr) {
        lua_pushinteger(L, g_context->renderer->GetStats().drawCalls); lua_setfield(L, -2, "drawCallsThisFrame");
        lua_pushinteger(L, g_context->renderer->GetStats().triangles); lua_setfield(L, -2, "trianglesThisFrame");
    }
    return 1;
}

int l_model_bounds(lua_State* L) {
    if (g_context->model == nullptr) return 0;
    const Vec3 lo = g_context->model->BoundsMin();
    const Vec3 hi = g_context->model->BoundsMax();
    lua_pushnumber(L, lo.x); lua_pushnumber(L, lo.y); lua_pushnumber(L, lo.z);
    lua_pushnumber(L, hi.x); lua_pushnumber(L, hi.y); lua_pushnumber(L, hi.z);
    return 6;
}

// model.mode(name) -> "solid" | "ghost" | "physical", or nil when the node is
// not there. The editor's object panel reads this to show the current mode.
int l_model_mode(lua_State* L) {
    const char* name = luaL_checkstring(L, 1);
    if (g_context == nullptr || g_context->nodeMode == nullptr) return 0;
    const char* mode = g_context->nodeMode(name);
    if (mode == nullptr) return 0;
    lua_pushstring(L, mode);
    return 1;
}

// model.setMode(name, mode) -> true, or nil plus the reason. Changing the mode of
// an object that is already placed must keep its transform: this only changes how
// the instance behaves, never where it is.
int l_model_set_mode(lua_State* L) {
    const char* name = luaL_checkstring(L, 1);
    const char* mode = luaL_checkstring(L, 2);
    if (g_context == nullptr || g_context->setNodeMode == nullptr) {
        lua_pushnil(L);
        lua_pushstring(L, "this engine build cannot change a node's mode");
        return 2;
    }
    if (!g_context->setNodeMode(name, mode)) {
        lua_pushnil(L);
        const char* why = g_context->nodeError != nullptr ? g_context->nodeError() : nullptr;
        lua_pushstring(L, why != nullptr ? why : "the node or the mode was refused");
        return 2;
    }
    lua_pushboolean(L, 1);
    return 1;
}

// player.enable(x, y, z): put the walker down with its feet there.
int l_player_enable(lua_State* L) {
    const double x = luaL_checknumber(L, 1);
    const double y = luaL_checknumber(L, 2);
    const double z = luaL_checknumber(L, 3);
    if (g_context != nullptr && g_context->walkerEnable != nullptr) g_context->walkerEnable(x, y, z);
    return 0;
}

// player.drive(dx, dz): metres per second in world axes. The walker keeps
// walking at that speed until it is changed or blocked.
int l_player_drive(lua_State* L) {
    const double dx = luaL_optnumber(L, 1, 0.0);
    const double dz = luaL_optnumber(L, 2, 0.0);
    if (g_context != nullptr && g_context->walkerDrive != nullptr) g_context->walkerDrive(dx, dz);
    return 0;
}

// player.position() -> x, y, z of the feet, and whether it is on the ground.
int l_player_position(lua_State* L) {
    if (g_context == nullptr || g_context->walkerPosition == nullptr) return 0;
    double x = 0.0, y = 0.0, z = 0.0;
    g_context->walkerPosition(&x, &y, &z);
    lua_pushnumber(L, x); lua_pushnumber(L, y); lua_pushnumber(L, z);
    lua_pushboolean(L, g_context->walkerGrounded != nullptr && g_context->walkerGrounded());
    return 4;
}

// people.spawn(path, x, z) -> index, or -1 when the file will not load. The
// model is placed where it is asked to stand and its walk clip starts.
int l_people_spawn(lua_State* L) {
    const char* path = luaL_checkstring(L, 1);
    const double x = luaL_optnumber(L, 2, 0.0);
    const double z = luaL_optnumber(L, 3, 0.0);
    if (g_context == nullptr || g_context->personSpawn == nullptr) { lua_pushinteger(L, -1); return 1; }
    lua_pushinteger(L, g_context->personSpawn(path, x, z));
    return 1;
}

// people.route(index, {x, z, x, z, ...}, speed): a loop of points on the
// pavement. The person walks to each in turn and starts again at the first.
int l_people_route(lua_State* L) {
    const int index = static_cast<int>(luaL_checkinteger(L, 1));
    luaL_checktype(L, 2, LUA_TTABLE);
    const int count = static_cast<int>(lua_rawlen(L, 2));
    std::vector<double> points(static_cast<size_t>(count));
    for (int i = 0; i < count; ++i) {
        lua_rawgeti(L, 2, i + 1);
        points[static_cast<size_t>(i)] = lua_tonumber(L, -1);
        lua_pop(L, 1);
    }
    const double speed = luaL_optnumber(L, 3, 1.35);
    if (g_context == nullptr || g_context->personRoute == nullptr) { lua_pushboolean(L, 0); return 1; }
    lua_pushboolean(L, g_context->personRoute(index, points.data(), count, speed));
    return 1;
}

// people.pause(index, seconds): how long this person stands at each point of the
// route before walking on. Two people standing close together talk.
int l_people_pause(lua_State* L) {
    const int index = static_cast<int>(luaL_checkinteger(L, 1));
    const double seconds = luaL_optnumber(L, 2, 0.0);
    if (g_context == nullptr || g_context->personPause == nullptr) { lua_pushboolean(L, 0); return 1; }
    lua_pushboolean(L, g_context->personPause(index, seconds));
    return 1;
}

// people.car(path, x, z) -> index. A vehicle drives a route and is drawn
// moving; it has no skeleton and no clips.
int l_people_car(lua_State* L) {
    const char* path = luaL_checkstring(L, 1);
    const double x = luaL_optnumber(L, 2, 0.0);
    const double z = luaL_optnumber(L, 3, 0.0);
    if (g_context == nullptr || g_context->vehicleSpawn == nullptr) { lua_pushinteger(L, -1); return 1; }
    lua_pushinteger(L, g_context->vehicleSpawn(path, x, z));
    return 1;
}

// people.phase(index, seconds): where in the walk cycle this person starts. One
// shared walk clip steps in unison otherwise, because every body is spawned on
// frame zero and every clip starts at zero.
int l_people_phase(lua_State* L) {
    const int index = static_cast<int>(luaL_checkinteger(L, 1));
    const double seconds = luaL_checknumber(L, 2);
    if (g_context == nullptr || g_context->personPhase == nullptr) { lua_pushboolean(L, 0); return 1; }
    lua_pushboolean(L, g_context->personPhase(index, seconds));
    return 1;
}

// people.talkWith(a, b): two people stop, face each other and hold a
// conversation - one speaks, the other listens, the turn passes, and now and then
// neither speaks.
int l_people_talk_with(lua_State* L) {
    const int first = static_cast<int>(luaL_checkinteger(L, 1));
    const int second = static_cast<int>(luaL_checkinteger(L, 2));
    if (g_context == nullptr || g_context->peopleTalk == nullptr) { lua_pushboolean(L, 0); return 1; }
    lua_pushboolean(L, g_context->peopleTalk(first, second));
    return 1;
}

// people.scale(index, metres) and people.tint(index, r, g, b): the scan is one
// person, so a street of them needs a height and a colour that are not all the same.
int l_people_scale(lua_State* L) {
    const int index = static_cast<int>(luaL_checkinteger(L, 1));
    const double metres = luaL_checknumber(L, 2);
    if (g_context == nullptr || g_context->personScale == nullptr) { lua_pushboolean(L, 0); return 1; }
    lua_pushboolean(L, g_context->personScale(index, metres));
    return 1;
}

int l_people_tint(lua_State* L) {
    const int index = static_cast<int>(luaL_checkinteger(L, 1));
    const double r = luaL_checknumber(L, 2);
    const double g = luaL_checknumber(L, 3);
    const double b = luaL_checknumber(L, 4);
    if (g_context == nullptr || g_context->personTint == nullptr) { lua_pushboolean(L, 0); return 1; }
    lua_pushboolean(L, g_context->personTint(index, r, g, b));
    return 1;
}

// people.stride(index, metres): how far this person's walk clip carries them in
// one cycle. The clip is then played at speed / stride, so the feet stay planted.
int l_people_stride(lua_State* L) {
    const int index = static_cast<int>(luaL_checkinteger(L, 1));
    const double metres = luaL_checknumber(L, 2);
    if (g_context == nullptr || g_context->personStride == nullptr) { lua_pushboolean(L, 0); return 1; }
    lua_pushboolean(L, g_context->personStride(index, metres));
    return 1;
}

// people.do_(index, "smoke", seconds): stage a moment for one person instead of
// waiting for the street to roll it. Named do_ because "do" is a Lua keyword.
int l_people_behaviour(lua_State* L) {
    const int index = static_cast<int>(luaL_checkinteger(L, 1));
    const char* behaviour = luaL_checkstring(L, 2);
    const double seconds = luaL_optnumber(L, 3, 8.0);
    if (g_context == nullptr || g_context->personBehaviour == nullptr) { lua_pushboolean(L, 0); return 1; }
    lua_pushboolean(L, g_context->personBehaviour(index, behaviour, seconds));
    return 1;
}

// people.load(path) -> how many actors the crowd file put in the scene, or -1.
int l_people_load(lua_State* L) {
    const char* path = luaL_checkstring(L, 1);
    if (g_context == nullptr || g_context->crowdLoad == nullptr) { lua_pushinteger(L, -1); return 1; }
    lua_pushinteger(L, g_context->crowdLoad(path));
    return 1;
}

int l_people_count(lua_State* L) {
    lua_pushinteger(L, (g_context != nullptr && g_context->personCount != nullptr) ? g_context->personCount() : 0);
    return 1;
}

// player.follow(on): whether the camera rides on the walker. Off lets a scene
// camera watch the body instead, which is how a capture shows a person stopped
// by a wall rather than the wall filling the frame.
int l_player_follow(lua_State* L) {
    const bool on = lua_toboolean(L, 1) != 0;
    if (g_context != nullptr && g_context->walkerFollow != nullptr) g_context->walkerFollow(on);
    return 0;
}

// place.model(path, x, y, z, rot) -> true, or nil plus the reason. The piece is
// read, built and pushed into the scene while the engine is running.
int l_place_model(lua_State* L) {
    const char* path = luaL_checkstring(L, 1);
    const double x = luaL_optnumber(L, 2, 0.0);
    const double y = luaL_optnumber(L, 3, 0.0);
    const double z = luaL_optnumber(L, 4, 0.0);
    const double rot = luaL_optnumber(L, 5, 0.0);
    if (g_context == nullptr || g_context->placeModel == nullptr) { lua_pushnil(L); lua_pushstring(L, "placing is not available"); return 2; }
    if (!g_context->placeModel(path, x, y, z, rot)) {
        lua_pushnil(L);
        lua_pushstring(L, g_context->nodeError != nullptr ? g_context->nodeError() : "could not place it");
        return 2;
    }
    lua_pushboolean(L, 1);
    return 1;
}

// collide.box(x0,y0,z0,x1,y1,z1) -> how many placed instances it overlaps.
// Ghosts are not among them: they are not there for anything that asks.
int l_collide_box(lua_State* L) {
    const double x0 = luaL_checknumber(L, 1), y0 = luaL_checknumber(L, 2), z0 = luaL_checknumber(L, 3);
    const double x1 = luaL_checknumber(L, 4), y1 = luaL_checknumber(L, 5), z1 = luaL_checknumber(L, 6);
    if (g_context == nullptr || g_context->overlapCount == nullptr) { lua_pushnumber(L, 0); return 1; }
    lua_pushnumber(L, g_context->overlapCount(x0, y0, z0, x1, y1, z1));
    return 1;
}

void RegisterFunction(lua_State* L, const char* name, lua_CFunction function) {
    lua_pushcfunction(L, function);
    lua_setglobal(L, name);
}

void RegisterTableFunction(lua_State* L, const char* table, const char* name, lua_CFunction function) {
    lua_getglobal(L, table);
    if (!lua_istable(L, -1)) {
        lua_pop(L, 1);
        lua_newtable(L);
        lua_pushvalue(L, -1);
        lua_setglobal(L, table);
    }
    lua_pushcfunction(L, function);
    lua_setfield(L, -2, name);
    lua_pop(L, 1);
}

// A scene file is data that a person may have been handed by someone else, so a
// script in it gets the libraries it needs to draw and nothing that reaches the
// host. luaL_openlibs also opens io, os, package and debug, and those are not
// sandboxes: io reads any file the process can read, os.execute runs a shell,
// os.remove deletes files, package.loadlib loads native code.
const luaL_Reg kSafeLibraries[] = {
    {LUA_GNAME, luaopen_base},
    {LUA_TABLIBNAME, luaopen_table},
    {LUA_STRLIBNAME, luaopen_string},
    {LUA_MATHLIBNAME, luaopen_math},
    {LUA_UTF8LIBNAME, luaopen_utf8},
    {nullptr, nullptr},
};

// Base functions that reach outside the state: dofile and loadfile read files,
// load compiles arbitrary chunks, require pulls in C modules.
const char* const kRemovedBaseFunctions[] = {"dofile", "loadfile", "load", "require"};

// How much work one call may do before it is stopped. Two million VM
// instructions is a few tens of milliseconds, which is a frame or two: enough for
// any real per-frame script, not enough for a loop that never ends.
constexpr long long kInstructionBudget = 2000000;
constexpr int kHookCount = 10000;
constexpr size_t kMemoryLimitBytes = 64u * 1024u * 1024u;

long long g_instructionsLeft = kInstructionBudget;
bool g_insideHook = false;

// The hook can only stop work between instructions, and one call like
// string.rep("x", 200 MB) allocates everything inside a single instruction. The
// limit has to be enforced where the memory is actually taken.
struct AllocationState {
    size_t used = 0;
    size_t limit = kMemoryLimitBytes;
};

AllocationState g_allocation;

void* LimitedAlloc(void* user, void* pointer, size_t oldSize, size_t newSize) {
    AllocationState* state = static_cast<AllocationState*>(user);
    if (newSize == 0) {
        if (pointer != nullptr) state->used -= oldSize;
        std::free(pointer);
        return nullptr;
    }
    const size_t current = state->used - (pointer != nullptr ? oldSize : 0u);
    if (current + newSize > state->limit) return nullptr;
    void* grown = std::realloc(pointer, newSize);
    if (grown != nullptr) state->used = current + newSize;
    return grown;
}

void LimitHook(lua_State* L, lua_Debug* debug) {
    (void)debug;
    if (g_insideHook) return;
    g_insideHook = true;
    g_instructionsLeft -= kHookCount;
    if (g_instructionsLeft <= 0) {
        g_insideHook = false;
        luaL_error(L, "the script ran past its budget of %d instructions; a per-frame script has to finish",
                   static_cast<int>(kInstructionBudget));
        return;
    }
    const size_t used = static_cast<size_t>(lua_gc(L, LUA_GCCOUNT, 0)) * 1024u;
    if (used > kMemoryLimitBytes) {
        g_insideHook = false;
        luaL_error(L, "the script went past its memory limit of %d MB",
                   static_cast<int>(kMemoryLimitBytes >> 20));
        return;
    }
    g_insideHook = false;
}

void ResetBudget(lua_State* L) {
    g_instructionsLeft = kInstructionBudget;
    g_insideHook = false;
    lua_sethook(L, LimitHook, LUA_MASKCOUNT, kHookCount);
}

void OpenLibraries(lua_State* L) {
    for (const luaL_Reg* library = kSafeLibraries; library->name != nullptr; ++library) {
        luaL_requiref(L, library->name, library->func, 1);
        lua_pop(L, 1);
    }
    for (const char* name : kRemovedBaseFunctions) {
        lua_pushnil(L);
        lua_setglobal(L, name);
    }
    ResetBudget(L);

    RegisterFunction(L, "print", l_print);

    lua_newtable(L); lua_setglobal(L, "time");
    RegisterTableFunction(L, "time", "now", l_time_now);
    RegisterTableFunction(L, "time", "delta", l_time_delta);

    lua_newtable(L); lua_setglobal(L, "camera");
    RegisterTableFunction(L, "camera", "get", l_camera_get);
    RegisterTableFunction(L, "camera", "set", l_camera_set);
    RegisterTableFunction(L, "camera", "lookAt", l_camera_look_at);
    RegisterTableFunction(L, "camera", "fov", l_camera_fov);
    RegisterTableFunction(L, "camera", "move", l_camera_move);
    RegisterTableFunction(L, "camera", "look", l_camera_look);

    lua_newtable(L); lua_setglobal(L, "input");
    RegisterTableFunction(L, "input", "forward", l_input_forward);
    RegisterTableFunction(L, "input", "right", l_input_right);
    RegisterTableFunction(L, "input", "up", l_input_up);
    RegisterTableFunction(L, "input", "sprint", l_input_sprint);
    RegisterTableFunction(L, "input", "lookX", l_input_look_x);
    RegisterTableFunction(L, "input", "lookY", l_input_look_y);

    lua_newtable(L); lua_setglobal(L, "scene");
    RegisterTableFunction(L, "scene", "name", l_scene_name);
    RegisterTableFunction(L, "scene", "stats", l_scene_stats);

    lua_newtable(L); lua_setglobal(L, "model");
    RegisterTableFunction(L, "model", "bounds", l_model_bounds);
    RegisterTableFunction(L, "model", "mode", l_model_mode);
    RegisterTableFunction(L, "model", "setMode", l_model_set_mode);

    lua_newtable(L); lua_setglobal(L, "player");
    RegisterTableFunction(L, "player", "enable", l_player_enable);
    RegisterTableFunction(L, "player", "drive", l_player_drive);
    RegisterTableFunction(L, "player", "position", l_player_position);
    RegisterTableFunction(L, "player", "follow", l_player_follow);

    lua_newtable(L); lua_setglobal(L, "people");
    RegisterTableFunction(L, "people", "spawn", l_people_spawn);
    RegisterTableFunction(L, "people", "route", l_people_route);
    RegisterTableFunction(L, "people", "pause", l_people_pause);
    RegisterTableFunction(L, "people", "count", l_people_count);
    RegisterTableFunction(L, "people", "car", l_people_car);
    RegisterTableFunction(L, "people", "stride", l_people_stride);
    RegisterTableFunction(L, "people", "phase", l_people_phase);
    RegisterTableFunction(L, "people", "talkWith", l_people_talk_with);
    RegisterTableFunction(L, "people", "scale", l_people_scale);
    RegisterTableFunction(L, "people", "tint", l_people_tint);
    RegisterTableFunction(L, "people", "do_", l_people_behaviour);
    RegisterTableFunction(L, "people", "load", l_people_load);

    lua_newtable(L); lua_setglobal(L, "collide");
    RegisterTableFunction(L, "collide", "box", l_collide_box);

    lua_newtable(L); lua_setglobal(L, "place");
    RegisterTableFunction(L, "place", "model", l_place_model);
}

} // namespace

ScriptHost::~ScriptHost() { Shutdown(); }

bool ScriptHost::Load(Platform& platform, const std::string& path, std::string* error) {
    std::vector<unsigned char> bytes;
    if (!platform.LoadFile(path.c_str(), &bytes)) {
        if (error) *error = "could not read the script '" + path + "'";
        return false;
    }
    path_ = path;
    g_context = &context_;

    state_ = luaL_newstate();
    if (state_ != nullptr) lua_setallocf(state_, LimitedAlloc, &g_allocation);
    if (state_ == nullptr) {
        if (error) *error = "could not create a Lua state";
        return false;
    }
    OpenLibraries(state_);

    ResetBudget(state_);

    const std::string source(bytes.begin(), bytes.end());
    if (luaL_loadbuffer(state_, source.c_str(), source.size(), path.c_str()) != LUA_OK ||
        lua_pcall(state_, 0, LUA_MULTRET, 0) != LUA_OK) {
        if (error) *error = std::string("script error: ") + lua_tostring(state_, -1);
        lua_pop(state_, 1);
        lua_close(state_);
        state_ = nullptr;
        return false;
    }

    active_ = true;
    return true;
}

bool ScriptHost::ReportError(const char* stage) {
    const char* message = lua_tostring(state_, -1);
    lastError_ = std::string(stage) + ": " + (message != nullptr ? message : "unknown error");
    std::fprintf(stderr, "lua: %s\n", lastError_.c_str());
    lua_pop(state_, 1);
    active_ = false;
    failed_ = true;
    return false;
}

void ScriptHost::Start() {
    if (!active_) return;
    ResetBudget(state_);
    lua_getglobal(state_, "onStart");
    if (!lua_isfunction(state_, -1)) { lua_pop(state_, 1); return; }
    if (lua_pcall(state_, 0, 0, 0) != LUA_OK) ReportError("onStart");
}

void ScriptHost::Update(double deltaSeconds) {
    if (!active_) return;
    ResetBudget(state_);
    context_.delta = deltaSeconds;
    context_.time += deltaSeconds;
    lua_getglobal(state_, "onUpdate");
    if (!lua_isfunction(state_, -1)) { lua_pop(state_, 1); return; }
    lua_pushnumber(state_, deltaSeconds);
    if (lua_pcall(state_, 1, 0, 0) != LUA_OK) ReportError("onUpdate");
}

void ScriptHost::Shutdown() {
    if (state_ != nullptr) {
        lua_close(state_);
        state_ = nullptr;
    }
    active_ = false;
    g_context = nullptr;
}

} // namespace nawah
