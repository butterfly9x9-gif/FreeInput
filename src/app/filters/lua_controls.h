#pragma once
#include "core/filters/controls.h"
extern "C" {
#include "lua.h"
#include "lauxlib.h"
}

namespace mapper::app::filters::snapshot {
// Only Lua values cross the call boundary. Even a saved reference in state
// cannot retain a pointer to the input report or observe subsequent samples.
inline int deny(lua_State* l){return luaL_error(l,"read-only controls");}
inline int length(lua_State* l){
    lua_pushinteger(l,lua_Integer(lua_rawlen(l,lua_upvalueindex(1))));
    return 1;
}
inline void freeze(lua_State* l){
    lua_newtable(l);
    lua_createtable(l,0,3);
    lua_pushvalue(l,-3);lua_setfield(l,-2,"__index");
    lua_pushcfunction(l,deny);lua_setfield(l,-2,"__newindex");
    lua_pushvalue(l,-3);lua_pushcclosure(l,length,1);lua_setfield(l,-2,"__len");
    lua_setmetatable(l,-2);
    lua_remove(l,-2);
}
inline void field(lua_State* l,const char* name,double v){
    lua_pushnumber(l,v);lua_setfield(l,-2,name);
}
inline void push(lua_State* l,const core::filters::Controls& c){
    lua_createtable(l,0,4);
    lua_createtable(l,0,2);
    for(int i=0;i<2;i++){
        lua_createtable(l,0,2);
        field(l,"x",c.sticks[2*i]);field(l,"y",c.sticks[2*i+1]);
        freeze(l);lua_setfield(l,-2,i?"right":"left");
    }
    freeze(l);lua_setfield(l,-2,"sticks");
    lua_createtable(l,0,2);
    field(l,"left",c.triggers[0]);field(l,"right",c.triggers[1]);
    freeze(l);lua_setfield(l,-2,"triggers");
    lua_createtable(l,int(c.buttons.size()),4);
    for(size_t i=0;i<c.buttons.size();++i){
        lua_pushboolean(l,c.buttons[i]);lua_rawseti(l,-2,lua_Integer(i+1));
        if(i<c.names.size()&&!c.names[i].empty()){
            lua_pushboolean(l,c.buttons[i]);lua_setfield(l,-2,c.names[i].c_str());
        }
    }
    const int hat=c.hats.empty()?0:c.hats.front();
    int bit=1;
    for(auto key:{"up","right","down","left"}){
        lua_pushboolean(l,hat&bit);lua_setfield(l,-2,key);bit<<=1;
    }
    freeze(l);lua_setfield(l,-2,"buttons");
    lua_createtable(l,0,3);
    lua_pushboolean(l,c.pressed);lua_setfield(l,-2,"pressed");
    field(l,"count",double(c.contacts.size()));
    lua_createtable(l,int(c.contacts.size()),0);
    lua_Integer n=0;
    for(auto& p:c.contacts){
        lua_createtable(l,0,3);
        field(l,"x",p.x);field(l,"y",p.y);field(l,"id",p.id);
        freeze(l);lua_rawseti(l,-2,++n);
    }
    freeze(l);lua_setfield(l,-2,"contacts");
    freeze(l);lua_setfield(l,-2,"touch");
    freeze(l);
}
}
