#include "config/json.h"
#include <stdexcept>
namespace mapper::config::json {
namespace {
[[noreturn]] void bad(const char* s){throw std::invalid_argument(std::string("Profile JSON: ")+s);}
class Parser {
    std::string_view s;Limits limits;std::size_t p{},nodes{};
    char take(){if(p==s.size())bad("unexpected end");return s[p++];}
    void ws(){while(p<s.size()&&(s[p]==' '||s[p]=='\n'||s[p]=='\r'||s[p]=='\t'))++p;}
    unsigned hex(){unsigned n{};for(int i=0;i<4;++i){auto c=take();n*=16;if(c>='0'&&c<='9')n+=c-'0';else if(c>='a'&&c<='f')n+=c-'a'+10;else if(c>='A'&&c<='F')n+=c-'A'+10;else bad("invalid unicode escape");}return n;}
    static void utf8(std::string& v,unsigned n){if(n<128)v+=char(n);else if(n<2048){v+=char(0xc0|(n>>6));v+=char(0x80|(n&63));}else if(n<65536){v+=char(0xe0|(n>>12));v+=char(0x80|((n>>6)&63));v+=char(0x80|(n&63));}else{v+=char(0xf0|(n>>18));v+=char(0x80|((n>>12)&63));v+=char(0x80|((n>>6)&63));v+=char(0x80|(n&63));}}
    std::string string(){if(take()!='"')bad("expected string");std::string v;for(;;){unsigned char c=take();if(c=='"')return v;if(c<32)bad("control character");if(c!='\\'){v+=char(c);continue;}switch(take()){case '"':v+='"';break;case '\\':v+='\\';break;case '/':v+='/';break;case 'b':v+='\b';break;case 'f':v+='\f';break;case 'n':v+='\n';break;case 'r':v+='\r';break;case 't':v+='\t';break;case 'u':{auto n=hex();if(n>=0xd800&&n<=0xdbff){if(take()!='\\'||take()!='u')bad("missing low surrogate");auto low=hex();if(low<0xdc00||low>0xdfff)bad("bad low surrogate");n=0x10000+((n-0xd800)<<10)+low-0xdc00;}else if(n>=0xdc00&&n<=0xdfff)bad("unpaired surrogate");utf8(v,n);break;}default:bad("invalid escape");}}}
    Value value(unsigned depth){ws();if(depth>limits.depth||++nodes>limits.nodes)bad("complexity limit");if(p==s.size())bad("missing value");auto c=s[p];if(c=='"')return {string()};
        if(c=='{'||c=='['){++p;bool object=c=='{';Value::Object o;Value::Array a;ws();if(p<s.size()&&s[p]==(object?'}':']')){++p;return object?Value{o}:Value{a};}for(;;){ws();std::string key;if(object){key=string();ws();if(take()!=':')bad("expected colon");}auto v=value(depth+1);if(object){if(!o.emplace(key,std::move(v)).second)bad("duplicate field");}else a.push_back(std::move(v));ws();auto end=take();if(end==(object?'}':']'))break;if(end!=',')bad("expected comma");}return object?Value{o}:Value{a};}
        for(auto literal:{std::string_view("true"),std::string_view("false"),std::string_view("null")})if(s.substr(p,literal.size())==literal){p+=literal.size();if(literal=="null")return {nullptr};return {literal=="true"};}
        auto start=p;if(c=='-')++p;if(p==s.size())bad("bad number");if(s[p]=='0')++p;else{if(s[p]<'1'||s[p]>'9')bad("expected value");while(p<s.size()&&s[p]>='0'&&s[p]<='9')++p;}
        auto digits=[&]{auto begin=p;while(p<s.size()&&s[p]>='0'&&s[p]<='9')++p;if(begin==p)bad("missing numeric digits");};
        if(p<s.size()&&s[p]=='.'){++p;digits();}if(p<s.size()&&(s[p]=='e'||s[p]=='E')){++p;if(p<s.size()&&(s[p]=='+'||s[p]=='-'))++p;digits();}return {Number{std::string(s.substr(start,p-start))}};
    }
public:explicit Parser(std::string_view text,Limits cap):s(text),limits(cap){}
    Value parse(){auto v=value(0);ws();if(p!=s.size())bad("trailing bytes");return v;}
};
void quote(std::string& s,std::string_view v){s+='"';constexpr char hex[]="0123456789abcdef";for(unsigned char c:v){if(c=='"'||c=='\\'){s+='\\';s+=char(c);}else if(c<32){s+="\\u00";s+=hex[c>>4];s+=hex[c&15];}else s+=char(c);}s+='"';}
void emit(std::string& s,const Value& j,unsigned d,bool pretty=true){std::visit([&](const auto& v){using T=std::decay_t<decltype(v)>;if constexpr(std::is_same_v<T,std::nullptr_t>)s+="null";else if constexpr(std::is_same_v<T,bool>)s+=v?"true":"false";else if constexpr(std::is_same_v<T,Number>)s+=v.text;else if constexpr(std::is_same_v<T,std::string>)quote(s,v);else{constexpr bool obj=std::is_same_v<T,Value::Object>;s+=obj?'{':'[';bool first=true;for(const auto& entry:v){if(!first)s+=',';if(pretty){s+='\n';s.append((d+1)*2,' ');}if constexpr(obj){quote(s,entry.first);s+=pretty?": ":":";emit(s,entry.second,d+1,pretty);}else emit(s,entry,d+1,pretty);first=false;}if(pretty&&!v.empty()){s+='\n';s.append(d*2,' ');}s+=obj?'}':']';}},j.data);}
}
Value parse(std::string_view s,Limits limits){
    if(s.size()>limits.bytes)bad(limits.bytes==4*1024*1024?"4 MiB limit":"size limit");
    if(s.starts_with("\xef\xbb\xbf"))s.remove_prefix(3);
    for(std::size_t i=0;i<s.size();) {
        const auto c=static_cast<unsigned char>(s[i++]);if(c<128)continue;
        unsigned n{},v{},minimum{};
        if(c>=0xc2&&c<=0xdf){n=1;v=c&31;minimum=128;}
        else if(c>=0xe0&&c<=0xef){n=2;v=c&15;minimum=2048;}
        else if(c>=0xf0&&c<=0xf4){n=3;v=c&7;minimum=65536;}else bad("invalid UTF-8");
        while(n--){if(i==s.size())bad("truncated UTF-8");const auto b=static_cast<unsigned char>(s[i++]);if((b&0xc0)!=0x80)bad("invalid UTF-8 continuation");v=(v<<6)|(b&63);}
        if(v<minimum||v>0x10ffff||(v>=0xd800&&v<=0xdfff))bad("invalid UTF-8 codepoint");
    }
    return Parser(s,limits).parse();
}
std::string compact(const Value& v){std::string s;emit(s,v,0,false);return s;}
std::string write(const Value& v){std::string s;emit(s,v,0);return s+'\n';}
}
