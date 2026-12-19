#include "Script.h"

#include <cstdio>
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

void OpenLibraries(lua_State* L) {
    luaL_openlibs(L);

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
    if (state_ == nullptr) {
        if (error) *error = "could not create a Lua state";
        return false;
    }
    OpenLibraries(state_);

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
    lua_getglobal(state_, "onStart");
    if (!lua_isfunction(state_, -1)) { lua_pop(state_, 1); return; }
    if (lua_pcall(state_, 0, 0, 0) != LUA_OK) ReportError("onStart");
}

void ScriptHost::Update(double deltaSeconds) {
    if (!active_) return;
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
