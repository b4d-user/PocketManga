#include "extensions/lua_host.hpp"
#include "extensions/html_selector.hpp"
#include "core/fs_util.hpp"
#include "core/log.hpp"
#include "yyjson.h"

extern "C" {
#include "lua.h"
#include "lauxlib.h"
#include "lualib.h"
}

#include <cstring>
#include <map>

namespace pm {

namespace {

const char* HTTP_KEY = "pm_http_client";
const char* HTML_MT = "pm_html_node";

struct HtmlUserdata {
    std::shared_ptr<HtmlNode> node;
};

HttpClient* get_http(lua_State* L) {
    lua_getfield(L, LUA_REGISTRYINDEX, HTTP_KEY);
    HttpClient* c = static_cast<HttpClient*>(lua_touserdata(L, -1));
    lua_pop(L, 1);
    return c;
}

std::map<std::string, std::string> read_headers(lua_State* L, int idx) {
    std::map<std::string, std::string> h;
    if (!lua_istable(L, idx)) return h;
    lua_pushnil(L);
    while (lua_next(L, idx) != 0) {
        if (lua_isstring(L, -2) && lua_isstring(L, -1)) {
            h[lua_tostring(L, -2)] = lua_tostring(L, -1);
        }
        lua_pop(L, 1);
    }
    return h;
}

std::string get_str_field(lua_State* L, int idx, const char* field, const std::string& def = "") {
    lua_getfield(L, idx, field);
    std::string res = def;
    if (lua_isstring(L, -1)) {
        res = lua_tostring(L, -1);
    }
    lua_pop(L, 1);
    return res;
}

int get_int_field(lua_State* L, int idx, const char* field, int def = 0) {
    lua_getfield(L, idx, field);
    int res = def;
    if (lua_isnumber(L, -1)) {
        res = static_cast<int>(lua_tointeger(L, -1));
    }
    lua_pop(L, 1);
    return res;
}

bool get_bool_field(lua_State* L, int idx, const char* field, bool def = false) {
    lua_getfield(L, idx, field);
    bool res = def;
    if (lua_isboolean(L, -1)) {
        res = lua_toboolean(L, -1) != 0;
    }
    lua_pop(L, 1);
    return res;
}

// --- http.get / http.post ---
int l_http_get(lua_State* L) {
    const char* url = luaL_checkstring(L, 1);
    auto headers = read_headers(L, 2);
    HttpClient* http = get_http(L);
    HttpResponse resp = http->get(url, headers);
    lua_newtable(L);
    lua_pushinteger(L, resp.status);
    lua_setfield(L, -2, "status");
    lua_pushlstring(L, resp.body.data(), resp.body.size());
    lua_setfield(L, -2, "body");
    lua_pushstring(L, resp.error.c_str());
    lua_setfield(L, -2, "error");
    lua_pushboolean(L, resp.ok() ? 1 : 0);
    lua_setfield(L, -2, "ok");
    return 1;
}

int l_http_post(lua_State* L) {
    const char* url = luaL_checkstring(L, 1);
    size_t blen = 0;
    const char* body = luaL_optlstring(L, 2, "", &blen);
    auto headers = read_headers(L, 3);
    HttpClient* http = get_http(L);
    HttpResponse resp = http->post(url, std::string(body, blen), headers);
    lua_newtable(L);
    lua_pushinteger(L, resp.status);
    lua_setfield(L, -2, "status");
    lua_pushlstring(L, resp.body.data(), resp.body.size());
    lua_setfield(L, -2, "body");
    lua_pushstring(L, resp.error.c_str());
    lua_setfield(L, -2, "error");
    lua_pushboolean(L, resp.ok() ? 1 : 0);
    lua_setfield(L, -2, "ok");
    return 1;
}

// --- json.decode / json.encode (yyjson) ---
void push_yyjson_val(lua_State* L, yyjson_val* v) {
    if (!v || yyjson_is_null(v)) {
        lua_pushnil(L);
    } else if (yyjson_is_bool(v)) {
        lua_pushboolean(L, yyjson_get_bool(v) ? 1 : 0);
    } else if (yyjson_is_sint(v)) {
        lua_pushinteger(L, static_cast<lua_Integer>(yyjson_get_sint(v)));
    } else if (yyjson_is_uint(v)) {
        lua_pushinteger(L, static_cast<lua_Integer>(yyjson_get_uint(v)));
    } else if (yyjson_is_real(v)) {
        lua_pushnumber(L, yyjson_get_real(v));
    } else if (yyjson_is_str(v)) {
        lua_pushlstring(L, yyjson_get_str(v), yyjson_get_len(v));
    } else if (yyjson_is_arr(v)) {
        lua_newtable(L);
        size_t idx, max;
        yyjson_val* item;
        yyjson_arr_foreach(v, idx, max, item) {
            push_yyjson_val(L, item);
            lua_rawseti(L, -2, static_cast<lua_Integer>(idx + 1));
        }
    } else if (yyjson_is_obj(v)) {
        lua_newtable(L);
        size_t idx, max;
        yyjson_val* key;
        yyjson_val* val;
        yyjson_obj_foreach(v, idx, max, key, val) {
            lua_pushlstring(L, yyjson_get_str(key), yyjson_get_len(key));
            push_yyjson_val(L, val);
            lua_rawset(L, -3);
        }
    } else {
        lua_pushnil(L);
    }
}

int l_json_decode(lua_State* L) {
    size_t len = 0;
    const char* s = luaL_checklstring(L, 1, &len);
    yyjson_doc* doc = yyjson_read(s, len, 0);
    if (!doc) {
        lua_pushnil(L);
        lua_pushstring(L, "invalid json");
        return 2;
    }
    push_yyjson_val(L, yyjson_doc_get_root(doc));
    yyjson_doc_free(doc);
    return 1;
}

yyjson_mut_val* lua_to_yyjson(lua_State* L, int idx, yyjson_mut_doc* doc, int depth) {
    if (depth > 32) return yyjson_mut_null(doc);
    int t = lua_type(L, idx);
    if (t == LUA_TNIL) return yyjson_mut_null(doc);
    if (t == LUA_TBOOLEAN) return yyjson_mut_bool(doc, lua_toboolean(L, idx) != 0);
    if (t == LUA_TNUMBER) {
        if (lua_isinteger(L, idx)) return yyjson_mut_sint(doc, lua_tointeger(L, idx));
        return yyjson_mut_real(doc, lua_tonumber(L, idx));
    }
    if (t == LUA_TSTRING) {
        size_t len = 0;
        const char* s = lua_tolstring(L, idx, &len);
        return yyjson_mut_strncpy(doc, s, len);
    }
    if (t == LUA_TTABLE) {
        int abs = lua_absindex(L, idx);
        size_t arr_len = lua_rawlen(L, abs);
        bool is_array = (arr_len > 0);
        if (is_array) {
            size_t count = 0;
            lua_pushnil(L);
            while (lua_next(L, abs) != 0) {
                ++count;
                lua_pop(L, 1);
            }
            if (count != arr_len) is_array = false;
        }
        if (is_array) {
            yyjson_mut_val* arr = yyjson_mut_arr(doc);
            for (size_t i = 1; i <= arr_len; ++i) {
                lua_rawgeti(L, abs, static_cast<lua_Integer>(i));
                yyjson_mut_arr_append(arr, lua_to_yyjson(L, -1, doc, depth + 1));
                lua_pop(L, 1);
            }
            return arr;
        }
        yyjson_mut_val* obj = yyjson_mut_obj(doc);
        lua_pushnil(L);
        while (lua_next(L, abs) != 0) {
            if (lua_type(L, -2) == LUA_TSTRING) {
                size_t klen = 0;
                const char* k = lua_tolstring(L, -2, &klen);
                yyjson_mut_val* mv = lua_to_yyjson(L, -1, doc, depth + 1);
                yyjson_mut_obj_add(obj, yyjson_mut_strncpy(doc, k, klen), mv);
            }
            lua_pop(L, 1);
        }
        return obj;
    }
    return yyjson_mut_null(doc);
}

int l_json_encode(lua_State* L) {
    yyjson_mut_doc* doc = yyjson_mut_doc_new(nullptr);
    yyjson_mut_doc_set_root(doc, lua_to_yyjson(L, 1, doc, 0));
    size_t len = 0;
    char* s = yyjson_mut_write(doc, 0, &len);
    if (s) {
        lua_pushlstring(L, s, len);
        std::free(s);
    } else {
        lua_pushstring(L, "null");
    }
    yyjson_mut_doc_free(doc);
    return 1;
}

// --- html.* bindings ---
int l_html_node_gc(lua_State* L) {
    HtmlUserdata* ud = static_cast<HtmlUserdata*>(luaL_checkudata(L, 1, HTML_MT));
    ud->~HtmlUserdata();
    return 0;
}

void push_html_node(lua_State* L, const std::shared_ptr<HtmlNode>& node) {
    void* mem = lua_newuserdata(L, sizeof(HtmlUserdata));
    new (mem) HtmlUserdata{node};
    luaL_getmetatable(L, HTML_MT);
    lua_setmetatable(L, -2);
}

int l_html_node_select(lua_State* L) {
    HtmlUserdata* ud = static_cast<HtmlUserdata*>(luaL_checkudata(L, 1, HTML_MT));
    const char* css = luaL_checkstring(L, 2);
    lua_newtable(L);
    if (ud->node) {
        auto found = ud->node->select(css);
        for (size_t i = 0; i < found.size(); ++i) {
            push_html_node(L, found[i]);
            lua_rawseti(L, -2, static_cast<lua_Integer>(i + 1));
        }
    }
    return 1;
}

int l_html_node_text(lua_State* L) {
    HtmlUserdata* ud = static_cast<HtmlUserdata*>(luaL_checkudata(L, 1, HTML_MT));
    std::string t = ud->node ? ud->node->inner_text() : "";
    lua_pushlstring(L, t.data(), t.size());
    return 1;
}

int l_html_node_attr(lua_State* L) {
    HtmlUserdata* ud = static_cast<HtmlUserdata*>(luaL_checkudata(L, 1, HTML_MT));
    const char* name = luaL_checkstring(L, 2);
    std::string v = ud->node ? ud->node->attr(name) : "";
    lua_pushlstring(L, v.data(), v.size());
    return 1;
}

int l_html_parse(lua_State* L) {
    size_t len = 0;
    const char* s = luaL_checklstring(L, 1, &len);
    push_html_node(L, parse_html(std::string(s, len)));
    return 1;
}

// --- url.encode ---
int l_url_encode(lua_State* L) {
    const char* s = luaL_checkstring(L, 1);
    std::string enc = HttpClient::url_encode(s);
    lua_pushlstring(L, enc.data(), enc.size());
    return 1;
}

// --- log.* ---
int l_log_info(lua_State* L) {
    log::info("lua", luaL_optstring(L, 1, ""));
    return 0;
}
int l_log_warn(lua_State* L) {
    log::warn("lua", luaL_optstring(L, 1, ""));
    return 0;
}
int l_log_error(lua_State* L) {
    log::error("lua", luaL_optstring(L, 1, ""));
    return 0;
}

} // namespace

LuaExtension::LuaExtension(const std::string& script_path, HttpClient& http)
    : script_path_(script_path), http_(http) {}

LuaExtension::~LuaExtension() {
    if (L_) {
        lua_close(L_);
        L_ = nullptr;
    }
}

void LuaExtension::register_bindings() {
    // Store HttpClient pointer in registry
    lua_pushlightuserdata(L_, &http_);
    lua_setfield(L_, LUA_REGISTRYINDEX, HTTP_KEY);

    // http library
    lua_newtable(L_);
    lua_pushcfunction(L_, l_http_get);
    lua_setfield(L_, -2, "get");
    lua_pushcfunction(L_, l_http_post);
    lua_setfield(L_, -2, "post");
    lua_setglobal(L_, "http");

    // json library
    lua_newtable(L_);
    lua_pushcfunction(L_, l_json_decode);
    lua_setfield(L_, -2, "decode");
    lua_pushcfunction(L_, l_json_encode);
    lua_setfield(L_, -2, "encode");
    lua_setglobal(L_, "json");

    // html metatable & library
    if (luaL_newmetatable(L_, HTML_MT)) {
        lua_newtable(L_);
        lua_pushcfunction(L_, l_html_node_select);
        lua_setfield(L_, -2, "select");
        lua_pushcfunction(L_, l_html_node_text);
        lua_setfield(L_, -2, "text");
        lua_pushcfunction(L_, l_html_node_attr);
        lua_setfield(L_, -2, "attr");
        lua_setfield(L_, -2, "__index");
        lua_pushcfunction(L_, l_html_node_gc);
        lua_setfield(L_, -2, "__gc");
    }
    lua_pop(L_, 1);

    lua_newtable(L_);
    lua_pushcfunction(L_, l_html_parse);
    lua_setfield(L_, -2, "parse");
    lua_setglobal(L_, "html");

    // url library
    lua_newtable(L_);
    lua_pushcfunction(L_, l_url_encode);
    lua_setfield(L_, -2, "encode");
    lua_setglobal(L_, "url");

    // log library
    lua_newtable(L_);
    lua_pushcfunction(L_, l_log_info);
    lua_setfield(L_, -2, "info");
    lua_pushcfunction(L_, l_log_warn);
    lua_setfield(L_, -2, "warn");
    lua_pushcfunction(L_, l_log_error);
    lua_setfield(L_, -2, "error");
    lua_setglobal(L_, "log");
}

bool LuaExtension::load(std::string& out_error) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (L_) {
        lua_close(L_);
        L_ = nullptr;
    }

    L_ = luaL_newstate();
    if (!L_) {
        out_error = "Failed to allocate Lua state";
        return false;
    }

    // Open safe standard libraries (omit os/io/debug for sandboxing)
    luaL_requiref(L_, "_G", luaopen_base, 1); lua_pop(L_, 1);
    luaL_requiref(L_, LUA_TABLIBNAME, luaopen_table, 1); lua_pop(L_, 1);
    luaL_requiref(L_, LUA_STRLIBNAME, luaopen_string, 1); lua_pop(L_, 1);
    luaL_requiref(L_, LUA_MATHLIBNAME, luaopen_math, 1); lua_pop(L_, 1);
    luaL_requiref(L_, LUA_UTF8LIBNAME, luaopen_utf8, 1); lua_pop(L_, 1);

    register_bindings();

    std::string code;
    if (!fs::read_file(script_path_, code)) {
        out_error = "Cannot read script: " + script_path_;
        return false;
    }

    if (luaL_loadbuffer(L_, code.data(), code.size(), script_path_.c_str()) != LUA_OK) {
        out_error = lua_tostring(L_, -1);
        lua_pop(L_, 1);
        return false;
    }

    if (lua_pcall(L_, 0, 1, 0) != LUA_OK) {
        out_error = lua_tostring(L_, -1);
        lua_pop(L_, 1);
        return false;
    }

    if (!lua_istable(L_, -1)) {
        out_error = "Extension must return a table";
        lua_pop(L_, 1);
        return false;
    }

    // Save returned module table into registry
    lua_setfield(L_, LUA_REGISTRYINDEX, "pm_ext_mod");

    lua_getfield(L_, LUA_REGISTRYINDEX, "pm_ext_mod");
    meta_.id = get_str_field(L_, -1, "id");
    meta_.name = get_str_field(L_, -1, "name", meta_.id);
    meta_.version = get_str_field(L_, -1, "version", "1.0");
    meta_.lang = get_str_field(L_, -1, "lang", "multi");
    meta_.base_url = get_str_field(L_, -1, "base_url");
    meta_.script_path = script_path_;
    lua_pop(L_, 1);

    if (meta_.id.empty()) {
        out_error = "Extension missing 'id'";
        return false;
    }
    return true;
}

bool LuaExtension::search(const std::string& query, int page, const std::string& lang,
                          SearchResult& out, std::string& out_error) {
    std::lock_guard<std::mutex> lock(mutex_);
    out = SearchResult();
    if (!L_) { out_error = "Extension not loaded"; return false; }

    lua_getfield(L_, LUA_REGISTRYINDEX, "pm_ext_mod");
    lua_getfield(L_, -1, "search");
    if (!lua_isfunction(L_, -1)) {
        lua_pop(L_, 2);
        out_error = "search() not implemented";
        return false;
    }
    lua_pushstring(L_, query.c_str());
    lua_pushinteger(L_, page);
    lua_newtable(L_);
    lua_pushstring(L_, lang.c_str());
    lua_setfield(L_, -2, "lang");

    if (lua_pcall(L_, 3, 1, 0) != LUA_OK) {
        out_error = lua_tostring(L_, -1);
        lua_pop(L_, 2);
        return false;
    }

    if (lua_istable(L_, -1)) {
        out.has_more = get_bool_field(L_, -1, "has_more", false);
        lua_getfield(L_, -1, "items");
        if (lua_istable(L_, -1)) {
            int n = static_cast<int>(lua_rawlen(L_, -1));
            for (int i = 1; i <= n; ++i) {
                lua_rawgeti(L_, -1, i);
                if (lua_istable(L_, -1)) {
                    Manga m;
                    m.source_id = meta_.id;
                    m.remote_id = get_str_field(L_, -1, "id");
                    m.title = get_str_field(L_, -1, "title");
                    m.alt_title = get_str_field(L_, -1, "alt_title");
                    m.author = get_str_field(L_, -1, "author");
                    m.description = get_str_field(L_, -1, "description");
                    m.status = get_str_field(L_, -1, "status");
                    m.cover_url = get_str_field(L_, -1, "cover_url");
                    if (!m.remote_id.empty() && !m.title.empty()) {
                        out.items.push_back(m);
                    }
                }
                lua_pop(L_, 1);
            }
        }
        lua_pop(L_, 1);
    }
    lua_pop(L_, 2);
    return true;
}

bool LuaExtension::get_manga(const std::string& remote_id, Manga& out, std::string& out_error) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!L_) { out_error = "Extension not loaded"; return false; }

    lua_getfield(L_, LUA_REGISTRYINDEX, "pm_ext_mod");
    lua_getfield(L_, -1, "get_manga");
    if (!lua_isfunction(L_, -1)) {
        lua_pop(L_, 2);
        return true; // optional
    }
    lua_pushstring(L_, remote_id.c_str());
    if (lua_pcall(L_, 1, 1, 0) != LUA_OK) {
        out_error = lua_tostring(L_, -1);
        lua_pop(L_, 2);
        return false;
    }
    if (lua_istable(L_, -1)) {
        out.source_id = meta_.id;
        out.remote_id = remote_id;
        std::string t = get_str_field(L_, -1, "title");
        if (!t.empty()) out.title = t;
        std::string at = get_str_field(L_, -1, "alt_title");
        if (!at.empty()) out.alt_title = at;
        std::string a = get_str_field(L_, -1, "author");
        if (!a.empty()) out.author = a;
        std::string d = get_str_field(L_, -1, "description");
        if (!d.empty()) out.description = d;
        std::string st = get_str_field(L_, -1, "status");
        if (!st.empty()) out.status = st;
        std::string cv = get_str_field(L_, -1, "cover_url");
        if (!cv.empty()) out.cover_url = cv;
    }
    lua_pop(L_, 2);
    return true;
}

bool LuaExtension::get_chapters(const std::string& manga_remote_id, const std::string& lang,
                                std::vector<Chapter>& out, std::string& out_error) {
    std::lock_guard<std::mutex> lock(mutex_);
    out.clear();
    if (!L_) { out_error = "Extension not loaded"; return false; }

    lua_getfield(L_, LUA_REGISTRYINDEX, "pm_ext_mod");
    lua_getfield(L_, -1, "get_chapters");
    if (!lua_isfunction(L_, -1)) {
        lua_pop(L_, 2);
        out_error = "get_chapters() not implemented";
        return false;
    }
    lua_pushstring(L_, manga_remote_id.c_str());
    lua_newtable(L_);
    lua_pushstring(L_, lang.c_str());
    lua_setfield(L_, -2, "lang");

    if (lua_pcall(L_, 2, 1, 0) != LUA_OK) {
        out_error = lua_tostring(L_, -1);
        lua_pop(L_, 2);
        return false;
    }

    if (lua_istable(L_, -1)) {
        int n = static_cast<int>(lua_rawlen(L_, -1));
        for (int i = 1; i <= n; ++i) {
            lua_rawgeti(L_, -1, i);
            if (lua_istable(L_, -1)) {
                Chapter c;
                c.source_id = meta_.id;
                c.remote_id = get_str_field(L_, -1, "id");
                c.volume = get_str_field(L_, -1, "volume");
                c.number = get_str_field(L_, -1, "number");
                c.title = get_str_field(L_, -1, "title");
                c.scanlator = get_str_field(L_, -1, "scanlator");
                c.lang = get_str_field(L_, -1, "lang");
                c.published_at = get_int_field(L_, -1, "published_at", 0);
                lua_getfield(L_, -1, "sort_order");
                if (lua_isnumber(L_, -1)) c.sort_order = lua_tonumber(L_, -1);
                lua_pop(L_, 1);
                if (!c.remote_id.empty()) {
                    out.push_back(c);
                }
            }
            lua_pop(L_, 1);
        }
    }
    lua_pop(L_, 2);
    return true;
}

bool LuaExtension::get_pages(const std::string& chapter_remote_id, bool data_saver,
                             std::vector<PageInfo>& out, std::string& out_error) {
    std::lock_guard<std::mutex> lock(mutex_);
    out.clear();
    if (!L_) { out_error = "Extension not loaded"; return false; }

    lua_getfield(L_, LUA_REGISTRYINDEX, "pm_ext_mod");
    lua_getfield(L_, -1, "get_pages");
    if (!lua_isfunction(L_, -1)) {
        lua_pop(L_, 2);
        out_error = "get_pages() not implemented";
        return false;
    }
    lua_pushstring(L_, chapter_remote_id.c_str());
    lua_newtable(L_);
    lua_pushboolean(L_, data_saver ? 1 : 0);
    lua_setfield(L_, -2, "data_saver");

    if (lua_pcall(L_, 2, 1, 0) != LUA_OK) {
        out_error = lua_tostring(L_, -1);
        lua_pop(L_, 2);
        return false;
    }

    if (lua_istable(L_, -1)) {
        int n = static_cast<int>(lua_rawlen(L_, -1));
        for (int i = 1; i <= n; ++i) {
            lua_rawgeti(L_, -1, i);
            PageInfo p;
            p.index = i - 1;
            if (lua_isstring(L_, -1)) {
                p.url = lua_tostring(L_, -1);
            } else if (lua_istable(L_, -1)) {
                p.url = get_str_field(L_, -1, "url");
                p.referer = get_str_field(L_, -1, "referer");
                p.user_agent = get_str_field(L_, -1, "user_agent");
            }
            if (!p.url.empty()) out.push_back(p);
            lua_pop(L_, 1);
        }
    }
    lua_pop(L_, 2);
    return true;
}

} // namespace pm
