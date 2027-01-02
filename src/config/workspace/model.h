#pragma once
#include "config/json_view.h"
#include "core/workspace/resolver.h"
#include "core/workspace/history.h"
#include <array>
#include <optional>
#include <utility>
#include <algorithm>

namespace mapper::config::orbit { struct SourceLayout; struct Review; }
namespace mapper::config::workspace {
namespace policy = core::workspace;
using std::string;
using json::Value;
using json::View;
using Object = Value::Object;
using Array = Value::Array;
using Strings = std::vector<string>;
using policy::Resources;
enum Side { In, Out };
inline constexpr std::array sides{In, Out};
inline string name(Side s) { return s == In ? "in" : "out"; }
inline Side opposite(Side s) { return s == In ? Out : In; }
inline Value number(size_t n) { return Value{json::Number{std::to_string(n)}}; }
inline void check(bool ok, const string& what) { if (!ok) throw std::invalid_argument(what); }
inline string required(View v) {
    auto text = v.str();
    check(text.size() <= 512 && text.find_first_not_of(" \t\r\n") != string::npos &&
          text.find('\0') == string::npos, "missing or invalid name");
    return text;
}
inline Object& object(Value& v) {
    if (std::holds_alternative<std::nullptr_t>(v.data)) v.data = Object{};
    return std::get<Object>(v.data);
}
inline Object fields(View v) {
    check(!v.p || v.get<Object>(), "object required");
    return v.object();
}
inline Value strings(const auto& list) {
    Array result;
    for (const auto& s : list) result.push_back(Value{s});
    return Value{std::move(result)};
}
inline Strings list(View v) {
    check(v.get<Array>(), "array required");
    Strings result;
    Resources seen;
    for (View item : v.list()) {
        auto s = required(item);
        check(seen.insert(s).second, "duplicate item " + s);
        result.push_back(s);
    }
    return result;
}
inline bool has(const auto& list, const string& id) {
    return std::find(list.begin(), list.end(), id) != list.end();
}
inline string key(size_t i, Side side, const string& port) {
    return std::to_string(i) + "|" + name(side) + "|" + port;
}
string uuid();
string signature(Side, View settings);
struct Preset {
    Value data;
    string effective;
    bool operator==(const Preset& p) const { return effective == p.effective; }
};
using Options = policy::History<Preset>;
policy::Origins read_origins(View);
const Preset& recall(const Options&,const string& layer_name,int variant=-1);
struct Memory {
    Strings ports;
    std::map<string, Options> options;
    bool offers(const string& port,const string& key) const {
        auto it=options.find(port);
        return it!=options.end()&&it->second.available(key);
    }
    Strings local_ports(const string& key) const {
        Strings result;
        for(auto& port:ports)if(offers(port,key))result.push_back(port);
        return result;
    }
};
struct Action {
    string id, title;
    Strings aliases;
    std::array<Memory, 2> history;
    Object extra;
    bool recorded{};
    // Explicit OCR library entries are suggestions, not successful runs.
    std::map<string,Resources> suggestions;
};
struct Binding {
    Strings ports;
    std::map<string, Value> settings;
    // Absent legacy settings are resolved in memory. Preserve their omission
    // if no history/default was materialized and no edit touched this binding.
    Resources implicit;
    bool cleared{};
};
struct Row {
    std::array<Binding, 2> links;
    bool defer{};
    Value automatic{Object{}};
    Object extra;
};
struct Profile {
    string id;
    // Transient editing/learning context. Empty is the base layer.
    string layer_name;
    Value metadata;
    std::map<string, Row> rows;
    Object instances;
    Object unused;
    // Borrowed for this edit only. The workspace codec never persists a
    // connected device as a profile tag or modifies the saved layout.
    const orbit::SourceLayout* connected{};
};
struct Workspace {
    std::vector<Action> actions;
    std::vector<Profile> profiles;
    size_t active{};
    Object extra;
    Profile& current() { return profiles.at(active); }
    Action& find(const string& id);
};
void validate_ownership(const Profile&);
Workspace decode(View, bool allow_empty_catalog=false);
void reindex(Object&,const std::map<string,string>&);
Value export_profile(const Workspace&,const string&);
void import_profile(Workspace&,View);
void rename_profile(Workspace&,View);
void delete_profile(Workspace&,View);
Value encode(const Workspace&);
Value active_projection(const Workspace&);
Preset snapshot(const Profile&, Side, const Value&);
void confirm_execution(Workspace&,const orbit::Review&,Object& basis,bool gravity_blocked);
void retain_history(Value& draft, View committed);
enum class Restore { Automatic, Selected };
Value restore(Profile&, const Preset&, Restore mode=Restore::Automatic);
struct Result {
    Array pending, notices, affected;
    // Only an explicit request to add an existing action may seed an empty row.
    std::map<string,Resources> seeds;
};
void complete(Workspace&, Result&);
void complete_all(Workspace&, Result&);
void command(Workspace&, View, Result&);
void device(Workspace&, View, Result&);
Action& numbered_action(Workspace&);
Array defaults_for_scope(const Workspace&);
void promote_pad(Workspace&,View,Result&);
void quick(Workspace&, View, Result&,const Resources& hold_gates={});
void table(Workspace&, View, Result&);
void rename_action(Workspace&, View);
void catalog_command(Workspace&, View);
void attach(Profile&, const Action&, Side, const string&, const Value&);
void check_setting(const Profile&,const Action&,Side,const string&,const Value&);
enum class BindingCheck { Bind, DeviceCopy };
void check_binding(const Profile&, const Action&, const Row&, BindingCheck = BindingCheck::Bind);
string normalize(string);
}
