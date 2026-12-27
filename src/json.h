// Just enough JSON to read what other programs write.
#pragma once
#include <map>
#include <string>
#include <vector>
struct Json {
    enum Kind { Null, Bool, Number, Text, List, Object } kind = Null;
    double number = 0;
    std::string text;
    std::vector<Json> list;
    std::map<std::string, Json> object;
    const Json* get(const char* key) const {
        auto it = object.find(key);
        return it == object.end() ? nullptr : &it->second;
    }
    static bool parse(const std::string& s, Json& out) {
        const char* p = s.c_str();
        return value(p, out, 0);
    }
private:
    static void skip(const char*& p) { while (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t') p++; }
    static bool string(const char*& p, std::string& out) {
        for (p++; *p && *p != '"'; p++) {
            if (*p == '\\' && !*++p) return false;
            out += *p;
        }
        return *p == '"' ? (p++, true) : false;
    }
    static bool value(const char*& p, Json& o, int depth) {
        if (depth > 40) return false;
        skip(p);
        if (*p == '"') return o.kind = Text, string(p, o.text);
        if (*p == '[' || *p == '{') {
            bool map = *p++ == '{';
            char end = map ? '}' : ']';
            o.kind = map ? Object : List;
            skip(p);
            if (*p == end) return p++, true;
            for (;;) {
                Json v;
                std::string k;
                skip(p);
                if (map) {
                    if (*p != '"' || !string(p, k)) return false;
                    skip(p);
                    if (*p++ != ':') return false;
                }
                if (!value(p, v, depth + 1)) return false;
                if (map) o.object[k] = std::move(v);
                else o.list.push_back(std::move(v));
                skip(p);
                if (*p == end) return p++, true;
                if (*p++ != ',') return false;
            }
        }
        for (const char* w : {"true", "false", "null"}) {
            size_t n = strlen(w);
            if (!strncmp(p, w, n)) return p += n, o.kind = *w == 'n' ? Null : Bool, o.number = *w == 't', true;
        }
        char* e;
        o.number = strtod(p, &e);
        if (e == p) return false;
        p = e;
        o.kind = Number;
        return true;
    }
};
