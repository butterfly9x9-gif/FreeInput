#include "config/workspace/layer_edit.h"
#include "config/workspace/pages.h"
#include "config/orbit/readers.h"
#include <cctype>

namespace mapper::config::workspace {
namespace {
void replace(string& s, const string& old, const string& next) {
    size_t i=0;
    while ((i=s.find(old,i))!=string::npos) {
        s.replace(i,old.size(),next);
        i+=next.size();
    }
}
string trim(const string& s) {
    auto first=s.find_first_not_of(" \t\n\r");
    return first==string::npos?"":s.substr(first,s.find_last_not_of(" \t\n\r")-first+1);
}
Strings parts(const Action& a) {
    auto title=a.title;
    replace(title,"／","/");
    Strings result;
    for (;;) {
        auto slash=title.find('/');
        auto word=trim(title.substr(0,slash));
        if (!word.empty()) result.push_back(word);
        if (slash==string::npos) break;
        title.erase(0,slash+1);
    }
    result.insert(result.end(),a.aliases.begin(),a.aliases.end());
    check(!result.empty(),"empty name");
    return result;
}
Strings matches(const Workspace& w,const string& text) {
    Strings ids;
    auto search=normalize(text);
    for (auto& a:w.actions) {
        auto names=parts(a);
        names.push_back(a.title);
        for (auto& n:names) if (normalize(n)==search) { ids.push_back(a.id); break; }
    }
    return ids;
}
string strip(string s) {
    replace(s,"（","("); replace(s,"）",")");
    for (auto word:{"(长按)","(按住)","(hold)","(Hold)","(HOLD)","按住","长按"}) replace(s,word,"");
    return trim(s);
}
string label(string s) {
    s=normalize(strip(s));
    replace(s," ","");
    for (auto prefix:{"键盘/","鼠标/","键盘","鼠标"}) if (s.starts_with(prefix)) s.erase(0,string(prefix).size());
    static const std::map<string,string> mouse{
        {"mouse1","左键"},{"mouse2","右键"},{"mouse3","中键"},{"mouse4","侧键1"},{"mouse5","侧键2"},
        {"lmb","左键"},{"rmb","右键"},{"mmb","中键"},{"滚轮向上","滚轮上"},{"滚轮向下","滚轮下"}};
    if (mouse.contains(s)) return "鼠标 / "+mouse.at(s);
    for (auto m:{"左键","右键","中键","侧键1","侧键2","滚轮上","滚轮下"}) if (s==m) return "鼠标 / "+s;
    static const std::map<string,string> keys{
        {"空格","Space"},{"空格键","Space"},{"空白键","Space"},{"回车","Enter"},{"回车键","Enter"},
        {"退格","Back"},{"backspace","Back"},{"左shift","Shift"},{"右shift","RShift"},
        {"左ctrl","Ctrl"},{"右ctrl","RCtrl"},{"左alt","Alt"},{"右alt","RAlt"},
        {"lctrl","Ctrl"},{"lshift","Shift"},{"lalt","Alt"},{"control","Ctrl"},{"leftshift","Shift"},
        {"leftctrl","Ctrl"},{"rightctrl","RCtrl"},{"rightshift","RShift"},{"up","↑"},{"down","↓"},
        {"left","←"},{"right","→"},{"delete","Del"},{"escape","Esc"},{"capslock","Caps"},
        {"pageup","PgUp"},{"pagedown","PgDn"}};
    if (keys.contains(s)) return "键盘 / "+keys.at(s);
    for (auto k:{"Tab","Back","Enter","Menu","Shift","RShift","Ctrl","RCtrl","Alt","RAlt","Space","Win",
                 "RWin","Esc","Caps","PgUp","PgDn","Ins","Home","Del","End","PrtSc","ScrLk","Pause"})
        if (normalize(k)==s) return "键盘 / "+string(k);
    if (s.empty() || s=="-" || s=="—") return {};
    if (s[0]>='a' && s[0]<='z') s[0]=char(s[0]-32);
    return "键盘 / "+s;
}
struct Line {
    string title, group, port, action, replacement;
    bool uncertain{}, skip{};
    string layer;
    int variant{-1};
};
std::vector<Line> parse_lines(const Workspace& w, View cmd) {
    std::vector<Line> rows;
    auto raw=table_rows(cmd);
    for (View v:View(raw).list()) {
        if (v["checked"].p && !v["checked"].flag()) continue;
        auto cells=v["cells"];
        auto word=v["name"].str(cells.at(0)["text"].str());
        string text=strip(word);
        auto key=v["key"].str(cells.at(1)["text"].str());
        if (word.starts_with("长按") || word.starts_with("按住")) {
            auto space=text.find(' ');
            if (space!=string::npos && space>0 &&
                text.substr(0,space).find_first_not_of("0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ")==string::npos) {
                if (key.empty()) key=text.substr(0,space);
                text=trim(text.substr(space+1));
            }
        }
        bool low=cells.at(0)["score"].num(1)<.76 || cells.at(1)["score"].num(1)<.65 ||
                 cells.list().size()>3 || v["uncertain"].flag();
        auto port=v["port"].str(label(key));
        rows.push_back({text,v["group"].str(),port,v["action"].str(),v["replace"].str(),
                        (!v["checked"].flag()&&low) || text.empty() || (port.empty()&&!v["nameOnly"].flag()),false,
                        v["layer"].str(cmd["layer"].str()),
                        v["variant"].integer(-1)});
    }
    if (!cmd["directions"].flag(true)) return rows;
    static const std::array<Resources,4> directions{{
        {"向前移动","前进","向前","move forward"},{"向右移动","右移","向右","move right"},
        {"向后移动","后退","向后","move backward"},{"向左移动","左移","向左","move left"}}};
    std::map<std::pair<string,string>,std::array<std::vector<Line*>,4>> sets;
    for (auto& r:rows) if (!r.uncertain && r.action.empty() && r.port.starts_with("键盘 / ") && matches(w,r.title).empty())
        for (size_t i=0;i<4;++i) if (directions[i].contains(normalize(r.title))) sets[{r.layer,r.group}][i].push_back(&r);
    for (auto& [group,axes]:sets) {
        Resources unique;
        for (auto& d:axes) if (d.size()==1) unique.insert(d.front()->port);
        if (unique.size()!=4) continue;
        string port="键盘 / 方向组:";
        for (auto& d:axes) {
            auto key=d.front()->port.substr(string("键盘 / ").size());
            replace(key,"%","%25"); replace(key,",","%2C");
            port+=key+",";
            d.front()->skip=true;
        }
        port.pop_back();
        *axes.front().front()=Line{"移动",group.second,port,{},{},false,false,group.first};
    }
    return rows;
}
}
string normalize(string s) {
    // Include full-width ASCII often produced by game fonts.
    string result;
    replace(s,"　"," ");
    for (size_t i=0;i<s.size();++i) {
        unsigned char c=s[i];
        if (c==0xef && i+2<s.size()) {
            int code=((s[i+1]&63)<<6)+(s[i+2]&63);
            if (code>=0xf01 && code<=0xf5e) { c=static_cast<unsigned char>(code-0xee0); i+=2; }
        }
        if (c==' ' || c=='\t' || c=='\n' || c=='\r') {
            if (!result.empty() && result.back()!=' ') result+=' ';
        } else result+=char(c>='A'&&c<='Z'?c+32:c);
    }
    return trim(result);
}
void rename_action(Workspace& w,View cmd) {
    Action fresh;
    fresh.title=required(cmd["name"]);
    if (cmd["aliases"].p) fresh.aliases=list(cmd["aliases"]);
    auto terms=parts(fresh);
    bool create=cmd["op"].str()=="create";
    fresh.id=create?cmd["id"].str(uuid()):required(cmd["action"]);
    for (auto& a:w.actions) {
        if (!create && a.id==fresh.id) continue;
        check(a.id!=fresh.id && normalize(parts(a).front())!=normalize(terms.front()),"duplicate action");
    }
    fresh.title=terms.front();
    fresh.aliases.clear();
    Resources seen{normalize(fresh.title)};
    for (size_t i=1;i<terms.size();++i)
        if (seen.insert(normalize(terms[i])).second) fresh.aliases.push_back(terms[i]);
    if (create) {
        const auto id=fresh.id,layer=cmd["layer"].str();
        w.actions.push_back(std::move(fresh));
        if(layer.empty())w.current().rows[id].extra["member"]=Value{true};
        else object(object(object(editable(w.current(),layer)).at("rows"))[id])["member"]=Value{true};
        return;
    }
    auto& a=w.find(fresh.id);
    auto old=parts(a);
    a.title=fresh.title; a.aliases=fresh.aliases;
    for (size_t i=1;i<old.size();++i) if (!seen.contains(normalize(old[i]))) {
        for (auto& p:w.profiles) {
            auto& meta=object(p.metadata);
            if (normalize(View(p.metadata)["gameNames"][a.id].str())==normalize(old[i]))
                object(meta["gameNames"]).erase(a.id);
            if (meta.contains("gameWords")) std::erase_if(object(meta["gameWords"]),[&](const auto& word) {
                if (View(word.second).str()!=a.id) return false;
                try { return View(json::parse(word.first)).at(1).str()==normalize(old[i]); }
                catch (const std::exception&) { return false; }
            });
        }
    }
}
namespace {
void apply_lines(Workspace& w,std::vector<Line>& lines,bool library,Result& result) {
    auto& p=w.current();
    Resources seen;
    for (auto& r:lines) {
        if (r.skip) continue;
        auto quote=[](const string& text) {
            auto s=json::write(Value{text});
            s.pop_back();
            return s;
        };
        auto word="["+quote(r.group)+","+quote(normalize(r.title))+"]";
        auto known=View(p.metadata)["gameWords"][word].str();
        auto ids=matches(w,r.title);
        if (r.action.empty()) {
            if (!known.empty() && (ids.empty()||has(ids,known))) r.action=known;
            else if (ids.size()==1 && known.empty()) r.action=ids.front();
            else if (!ids.empty() || !known.empty()) r.uncertain=true;
        }
        if (r.uncertain) {
            result.pending.push_back(Value{Object{{"kind",Value{string("table")}},{"name",Value{r.title}},
                {"port",Value{r.port}},{"actions",strings(ids)}}});
            continue;
        }
        if (r.action.empty()) {
            auto& created=w.actions.emplace_back();
            created.id=uuid(); created.title=r.title;
            r.action=created.id;
        }
        auto& a=w.find(r.action);
        check(seen.insert(a.id).second,"duplicate table action");
        if(r.port.empty()){
            if(!library){
                p.rows[a.id].extra["member"]=Value{true};
                object(object(p.metadata)["gameWords"])[word]=Value{a.id};
                for(auto& n:parts(a))if(normalize(n)==normalize(r.title))
                    object(object(p.metadata)["gameNames"])[a.id]=Value{n};
            }
            result.affected.push_back(Value{a.id});
            continue;
        }
        std::vector<orbit::Issue> notes;
        auto target=orbit::output(r.port,Value{Object{}},r.port,notes);
        auto& history=a.history[Out].options;
        if (library) {
            if (!a.history[Out].offers(r.port,p.layer_name)) {
                a.suggestions[p.layer_name].insert(r.port);
                if(!history.contains(r.port))a.history[Out].ports.push_back(r.port);
                history[r.port].import({Value{Object{}},signature(Out,Value{Object{}})},{p.layer_name});
                for (auto& other:w.profiles) defer_library_output(other,a.id,p.layer_name);
            }
            continue;
        }
        auto& row=p.rows[a.id];
        auto& output=row.links[Out];
        if (!output.settings.contains(r.port)) {
            if (!output.ports.empty()) {
                check(output.settings.erase(r.replacement)>0,"output replacement required");
                std::erase(output.ports,r.replacement);
            }
            if (target.transfer==orbit::plan::Transfer::Directions) {
                auto& layout=object(object(p.metadata)["layout"]);
                auto groups=layout.contains("keyGroups")?list(layout["keyGroups"]):Strings{};
                if (!has(groups,r.port)) {
                    for (auto& old:groups) {
                        auto group=orbit::output(old,Value{Object{}},old,notes);
                        for (auto& key:group.resources) check(!has(target.resources,key),"direction groups overlap");
                    }
                    groups.push_back(r.port);
                    layout["keyGroups"]=strings(groups);
                }
            }
            Value settings{Object{}};
            if (a.history[Out].offers(r.port,p.layer_name)) {
                settings=recall(history.at(r.port),p.layer_name,r.variant).data;
            }
            attach(p,a,Out,r.port,settings);
            check_binding(p,a,row);
        }
        auto group=View(p.metadata)["libraryId"].str();
        for (auto& variant:w.profiles) {
            if (&variant!=&p && (group.empty()||View(variant.metadata)["libraryId"].str()!=group)) continue;
            auto& meta=object(variant.metadata);
            object(meta["gameWords"])[word]=Value{a.id};
            for (auto& n:parts(a)) if (normalize(n)==normalize(r.title)) object(meta["gameNames"])[a.id]=Value{n};
        }
        result.affected.push_back(Value{a.id});
    }
}
}
void table(Workspace& w,View cmd,Result& result){
    const bool library=cmd["libraryOnly"].flag();
    std::map<string,std::vector<Line>> groups;
    for(auto& row:parse_lines(w,cmd))if(!row.skip)groups[row.layer].push_back(std::move(row));
    if(!library)stage_layers(w,cmd["layers"]);
    // Resolve and persist all rows in a single workspace transaction. A
    // duplicate name in another layer reuses the same stable action ID.
    for(auto& [id,rows]:groups){
        if(library){
            auto& p=w.current();
            if(!id.empty())p.layer_name=library_key(find_layer(p,id));
            apply_lines(w,rows,true,result);
            p.layer_name.clear();
        }else in_layer(w,id,result,[&]{apply_lines(w,rows,false,result);});
    }
}
}
