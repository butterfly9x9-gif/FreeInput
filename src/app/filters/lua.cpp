#include "app/filters/lua.h"
extern "C" {
#include "lua.h"
#include "lauxlib.h"
#include "lualib.h"
}
#include <cstdlib>
#include <cstdio>
#include <cmath>
#include <stdexcept>

namespace mapper::app::filters {
namespace {
struct VM final:Processor {
    static constexpr size_t limit=384*1024;
    static constexpr int instructions=12000;
    size_t used{};
    std::string_view source;
    Parameters values;
    int dim;
    std::shared_ptr<Alarm> alarm;
    bool failed{},over{};
    Sample* sample{};
    lua_State* L{};
    static VM& self(lua_State* l){return **static_cast<VM**>(lua_getextraspace(l));}
    static void* allocate(void* context,void* old,size_t bytes,size_t requested){
        auto& total=static_cast<VM*>(context)->used;
        if(!old)bytes=0;
        if(!requested){std::free(old);total-=bytes;return nullptr;}
        if(requested>limit-total+bytes)return nullptr;
        void* p=std::realloc(old,requested);
        if(p)total=total-bytes+requested;
        return p;
    }
    static void exhausted(lua_State* l,lua_Debug*){
        self(l).over=true;
        luaL_error(l,"instruction budget exceeded");
    }
    static void number(lua_State* l,const char* k,double v){
        lua_pushnumber(l,v);lua_setfield(l,-2,k);
    }
    // Each chunk gets an empty environment except for deterministic math.
    // No base library, loaders, protected calls, metatables or coroutines.
    static void environment(lua_State* l){
        lua_newtable(l);
        luaopen_math(l);
        for(auto key:{"random","randomseed"}){
            lua_pushnil(l);lua_setfield(l,-2,key);
        }
        lua_setfield(l,-2,"math");
    }
    static constexpr int function=1,history=2;
    static int init(lua_State* l){
        auto code=self(l).source;
        if(luaL_loadbufferx(l,code.data(),code.size(),"filter","t")!=LUA_OK)return lua_error(l);
        environment(l);
        lua_pushvalue(l,-1);lua_setupvalue(l,-3,1);
        lua_insert(l,-2);lua_call(l,0,0);
        lua_getfield(l,-1,"process");
        if(!lua_isfunction(l,-1)||lua_iscfunction(l,-1))return luaL_error(l,"missing process(input, state, params)");
        for(int i=1;auto key=lua_getupvalue(l,-1,i);++i){
            if(std::string_view(key)!="_ENV")return luaL_error(l,"use state, not captured variables");
            lua_pop(l,1);
        }
        lua_rawseti(l,LUA_REGISTRYINDEX,LUA_RIDX_LAST+function);
        return clear(l);
    }
    static int clear(lua_State* l){
        lua_newtable(l);
        lua_rawseti(l,LUA_REGISTRYINDEX,LUA_RIDX_LAST+history);
        lua_rawgeti(l,LUA_REGISTRYINDEX,LUA_RIDX_LAST+function);
        environment(l);
        lua_setupvalue(l,-2,1);
        return 0;
    }
    static constexpr const char* axes[]={"x","y","z"};
    static int execute(lua_State* l){
        auto& vm=self(l);
        auto& f=*vm.sample;
        lua_rawgeti(l,LUA_REGISTRYINDEX,LUA_RIDX_LAST+function);
        lua_createtable(l,0,6);
        for(int i=0;i<vm.dim;i++)number(l,axes[i],f.value[i]);
        number(l,"dt",f.seconds);number(l,"dimension",vm.dim);
        if(f.has_acceleration){
            lua_createtable(l,0,3);
            for(int i=0;i<3;i++)number(l,axes[i],f.acceleration[i]);
            lua_setfield(l,-2,"accel");
        }
        lua_rawgeti(l,LUA_REGISTRYINDEX,LUA_RIDX_LAST+history);
        lua_createtable(l,0,int(vm.values.size()));
        for(auto& [k,v]:vm.values)number(l,k.c_str(),v);
        lua_call(l,3,1);
        if(!lua_istable(l,-1))return 0;
        Vector out=f.value;
        for(int i=0;i<vm.dim;i++){
            if(lua_getfield(l,-1,axes[i])!=LUA_TNUMBER)return 0;
            double v=lua_tonumber(l,-1);lua_pop(l,1);
            if(!std::isfinite(v)||std::abs(v)>1000000)return 0;
            out[i]=v;
        }
        f.value=out;
        lua_pushboolean(l,1);
        return 1;
    }
    int call(lua_CFunction fn,int n)noexcept{
        lua_settop(L,0);
        lua_pushcfunction(L,fn);
        lua_sethook(L,exhausted,LUA_MASKCOUNT,instructions);
        return lua_pcall(L,0,n,0);
    }
    bool ok(int status)noexcept{
        if(status==LUA_OK)return true;
        failed=true;
        *alarm=over?Failure::Budget:status==LUA_ERRMEM?Failure::Memory:Failure::Script;
        return false;
    }
    VM(const Package& p,const Parameters& args,int d,std::shared_ptr<Alarm> a):source(p.code),dim(d),alarm(std::move(a)){
        for(const auto& [key,param]:p.parameters){
            double x=args.contains(key)?args.at(key):param.initial;
            if(!(x>=param.low&&x<=param.high)||(param.integral&&std::trunc(x)!=x))
                throw std::invalid_argument("滤波参数超出范围");
            values.emplace(key,x);
        }
        for(auto& [k,v]:args)if(!p.parameters.contains(k))throw std::invalid_argument("未知滤波参数");
        L=lua_newstate(allocate,this);
        if(!L)throw std::bad_alloc();
        *static_cast<VM**>(lua_getextraspace(L))=this;
        const int status=call(init,0);
        source={};
        if(!ok(status)){
            auto msg=lua_type(L,-1)==LUA_TSTRING?lua_tostring(L,-1):"initialization failed";
            char detail[240]{};
            std::snprintf(detail,sizeof detail,"Lua: %.215s",msg);
            lua_close(L);L=nullptr;
            throw std::invalid_argument(detail);
        }
    }
    ~VM()override{if(L)lua_close(L);}
    void reset()noexcept override{if(!failed)ok(call(clear,0));}
    bool process(Sample& f)noexcept override{
        if(failed)return false;
        sample=&f;
        const int status=call(execute,1);
        sample=nullptr;
        if(!ok(status))return false;
        if(!lua_toboolean(L,-1)){failed=true;*alarm=Failure::Output;return false;}
        return true;
    }
};
}
std::unique_ptr<Processor> instantiate(const Package& p,const Parameters& args,int dim,std::shared_ptr<Alarm> alarm){
    return std::make_unique<VM>(p,args,dim,std::move(alarm));
}
void validate(const Package& p){
    for(int d=1;d<=3;d++)if(p.dimensions[d]){
        auto alarm=std::make_shared<Alarm>();
        auto instance=instantiate(p,{},d,alarm);
        for(int i=0;i<24;++i){
            if(i==12)instance->reset();
            double x=i%3?i*.8:0;
            Sample sample{{x,-x,x*.25},.001,{0,9.81,0},i<12};
            if(!instance->process(sample)){
                if(*alarm==Failure::Output)throw std::invalid_argument("输出缺少对应轴，或数值无效、超限");
                if(*alarm==Failure::Budget)throw std::invalid_argument("单次调用超过 12000 条指令");
                if(*alarm==Failure::Memory)throw std::invalid_argument("超过 384 KiB 内存限制");
                throw std::invalid_argument("试运行失败，请检查各维度、可选加速度和 math 函数");
            }
        }
    }
}
}
