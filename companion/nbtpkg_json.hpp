// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#ifndef NBTPM_COMPANION_NBTPKG_JSON_HPP
#define NBTPM_COMPANION_NBTPKG_JSON_HPP
#include "../src/fs.hpp"
#include <map>
namespace npmcompanion {

// Minimal JSON subset for nbtpkg manifests. Objects, arrays, strings, integers, booleans, null.
struct JsonValue {
    enum Kind { Null, Bool, Number, String, Array, Object };
    Kind kind;
    bool boolean;
    long long number;
    std::string text;
    std::vector<JsonValue> items;
    std::map<std::string,JsonValue> fields;
    JsonValue():kind(Null),boolean(false),number(0){}
    const JsonValue* get(const char* key) const {
        std::map<std::string,JsonValue>::const_iterator it=fields.find(key);
        return it==fields.end()?0:&it->second;
    }
    bool has(const char* key) const { return get(key)!=0; }
};

class JsonParser {
    const char* p_; const char* end_;
    void skip(){ while(p_<end_ && (*p_==' '||*p_=='\n'||*p_=='\r'||*p_=='\t')) ++p_; }
    char peek(){ skip(); return p_<end_?*p_:0; }
    char take(){ skip(); npm::need(p_<end_,"BT011","Truncated JSON"); return *p_++; }
    std::string parseString(){
        npm::need(take()=='"',"BT011","Expected string");
        std::string out;
        while(p_<end_){
            char c=*p_++;
            if(c=='"') return out;
            if(c=='\\'){
                npm::need(p_<end_,"BT011","Truncated escape");
                char e=*p_++;
                if(e=='"'||e=='\\'||e=='/') out+=e;
                else if(e=='n') out+='\n';
                else if(e=='t') out+='\t';
                else if(e=='r') out+='\r';
                else if(e=='u'){
                    npm::need(p_+4<=end_,"BT011","Truncated unicode escape");
                    unsigned v=0;
                    for(int i=0;i<4;++i){
                        char h=*p_++;
                        v<<=4;
                        if(h>='0'&&h<='9') v+=unsigned(h-'0');
                        else if(h>='a'&&h<='f') v+=unsigned(h-'a'+10);
                        else if(h>='A'&&h<='F') v+=unsigned(h-'A'+10);
                        else throw npm::Error("BT011","Invalid unicode escape");
                    }
                    npm::need(v>=32 && v<=126,"BT011","Non-ASCII unicode escape refused");
                    out+=char(v);
                } else throw npm::Error("BT011","Unsupported escape");
            } else {
                npm::need((unsigned char)c>=32,"BT011","Control character in string");
                out+=c;
            }
            npm::need(out.size()<=1<<20,"BT011","JSON string too large");
        }
        throw npm::Error("BT011","Unterminated string");
    }
    long long parseNumber(){
        skip(); const char* start=p_;
        if(peek()=='-') ++p_;
        npm::need(p_<end_ && *p_>='0' && *p_<='9',"BT011","Expected number");
        if(*p_=='0'){ ++p_; npm::need(p_>=end_ || (*p_!='0' && (*p_<'0'||*p_>'9')),"BT011","Leading zero"); }
        else while(p_<end_ && *p_>='0' && *p_<='9') ++p_;
        npm::need(p_>=end_ || (*p_!='.' && *p_!='e' && *p_!='E'),"BT011","Non-integer JSON number");
        std::string digits(start,p_-start);
        errno=0; long long v=strtoll(digits.c_str(),0,10);
        npm::need(errno==0,"BT011","JSON number out of range");
        return v;
    }
    JsonValue parseValue(unsigned depth){
        npm::need(depth<=16,"BT011","JSON too deep");
        char c=peek();
        JsonValue v;
        if(c=='"'){ v.kind=JsonValue::String; v.text=parseString(); return v; }
        if(c=='{'){
            take(); v.kind=JsonValue::Object;
            if(peek()=='}'){ take(); return v; }
            while(true){
                std::string key=parseString();
                npm::need(take()==':',"BT011","Expected colon");
                npm::need(v.fields.find(key)==v.fields.end(),"BT011","Duplicate JSON key");
                v.fields[key]=parseValue(depth+1);
                char n=take();
                if(n=='}') break;
                npm::need(n==',',"BT011","Expected comma");
            }
            return v;
        }
        if(c=='['){
            take(); v.kind=JsonValue::Array;
            if(peek()==']'){ take(); return v; }
            while(true){
                v.items.push_back(parseValue(depth+1));
                char n=take();
                if(n==']') break;
                npm::need(n==',',"BT011","Expected comma");
            }
            return v;
        }
        if(c=='t'){ npm::need(end_-p_>=4 && std::string(p_,4)=="true","BT011","Expected true"); p_+=4; v.kind=JsonValue::Bool; v.boolean=true; return v; }
        if(c=='f'){ npm::need(end_-p_>=5 && std::string(p_,5)=="false","BT011","Expected false"); p_+=5; v.kind=JsonValue::Bool; v.boolean=false; return v; }
        if(c=='n'){ npm::need(end_-p_>=4 && std::string(p_,4)=="null","BT011","Expected null"); p_+=4; v.kind=JsonValue::Null; return v; }
        if(c=='-' || (c>='0'&&c<='9')){ v.kind=JsonValue::Number; v.number=parseNumber(); return v; }
        throw npm::Error("BT011","Unexpected JSON token");
    }
public:
    explicit JsonParser(const std::string& text):p_(text.data()),end_(text.data()+text.size()){}
    JsonValue parse(){
        JsonValue v=parseValue(0);
        skip();
        npm::need(p_==end_,"BT011","Trailing JSON data");
        return v;
    }
};

inline JsonValue parseJson(const std::string& text){ return JsonParser(text).parse(); }

} // namespace
#endif
