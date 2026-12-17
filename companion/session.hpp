// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#ifndef NBTPM_COMPANION_SESSION_HPP
#define NBTPM_COMPANION_SESSION_HPP
#include "inbox.hpp"
#include "../src/ui_catalog.hpp"
namespace npmcompanion {
struct RuntimeStatus {std::string firmware,storeDigest;unsigned seconds,hmiPid,mapping;bool mutations;RuntimeStatus():seconds(0),hmiPid(0),mapping(2),mutations(false){} };
struct AgentState {bool installed,autostart;std::string message;AgentState():installed(false),autostart(false){} };
class Runtime {
public:
    virtual ~Runtime(){}
    virtual RuntimeStatus status()=0;
    virtual npm::uicatalog::Catalog inventory()=0;
    virtual void validateArchive(const OfferData& offer,const std::string& archive)=0;
    virtual std::string commit(const OfferData& offer,const std::string& archive)=0;
    virtual void stop()=0;
    virtual std::string startSsh(){throw npm::Error("BT007","Update the Bluetooth agent to start SSH");}
    virtual AgentState manageAgent(const std::string&){throw npm::Error("BT007","Installed agent management unavailable");}
};
class Session {
    std::string session;Inbox& inbox;Runtime& runtime;uint32_t previousRequest;
    static OfferData offer(Reader& in){OfferData o;o.operation=in.text(32);o.digest=in.text(64);o.size=in.number();o.kind=in.text(8);o.app=in.text(64);o.version=in.text(40);o.encode();return o;}
public:
    Session(const std::string& identity,Inbox& store,Runtime& operations):session(identity),inbox(store),runtime(operations),previousRequest(0){npm::need(operationId(identity),"BT001","Invalid session identity");}
    Frame dispatch(const Frame& frame){
        npm::need(frame.flags==0 && frame.id>previousRequest && frame.type>=Status && frame.type<=Ping,"BT001","Unexpected or replayed request");previousRequest=frame.id;
        Writer out;out.number(0);out.text(frame.type==Status?"OK PING":"OK");
        try{
            Reader in(frame.data);
            switch(frame.type){
            case Ping:in.end();break;
            case Status:{
                in.end();RuntimeStatus value=runtime.status();npm::need(npm::hex(value.firmware) && (value.storeDigest.empty() || npm::hex(value.storeDigest)) && value.mapping<=2,"BT001","Invalid runtime status");
                out.text(session);out.text(value.firmware);out.number(value.seconds);out.text(value.storeDigest);out.number(value.hmiPid);out.number(value.mapping);out.number(value.mutations?1:0);break;
            }
            case Inventory:{
                in.end();npm::uicatalog::Catalog value=runtime.inventory();npm::need(value.rows.size()<=32 && value.omitted<=4096,"BT001","Inventory limit");
                out.number(unsigned(value.rows.size()));out.number(value.omitted);
                for(size_t i=0;i<value.rows.size();++i){const npm::uicatalog::Row& row=value.rows[i];npm::need(npm::uicatalog::visible(row),"BT001","Protected inventory row");out.text(row.id);out.text(row.version);out.number(row.enabled);out.number(row.autostart);out.number(row.kind);out.number(row.source);}break;
            }
            case Offer:{OfferData o=offer(in);in.end();out.number(inbox.begin(o));break;}
            case Chunk:{OfferData o=offer(in);unsigned offset=in.number();std::string bytes=in.bytes(MaxChunk);in.end();out.number(inbox.chunk(o,offset,bytes));break;}
            case Verify:{OfferData o=offer(in);in.end();inbox.verify(o);runtime.validateArchive(o,inbox.archive(o));break;}
            case Commit:{
                OfferData o=offer(in);in.end();inbox.verify(o);runtime.validateArchive(o,inbox.archive(o));
                inbox.commitIntent(o);
                // A throw or process death after this point leaves an unknown
                // commit. Neither a reconnect nor duplicate packet replays it.
                std::string result;
                try{result=runtime.commit(o,inbox.archive(o));}
                catch(const std::exception& e){
                    // The installer may have already published files. Preserve its diagnostic
                    // for a later query without authorizing another commit.
                    std::string detail(e.what());
                    if(detail.size()>1024)detail.resize(1024);
                    for(size_t i=0;i<detail.size();++i)
                        if((unsigned char)detail[i]<32 || (unsigned char)detail[i]>126)detail[i]=' ';
                    inbox.result(o,"unknown\nInstaller error: "+detail+"\n");
                    throw;
                }
                inbox.result(o,result);out.text(result);break;
            }
            case Operation:{OfferData o=offer(in);in.end();out.text(inbox.state(o));break;}
            case Stop:in.end();runtime.stop();break;
            case SshStart:in.end();out.text(runtime.startSsh());break;
            case AgentManage:{std::string action=in.text(8);in.end();npm::need(action=="status" || action=="enable" || action=="disable" || action=="remove" || action=="details" || action=="startup","BT001","Unknown agent action");AgentState state=runtime.manageAgent(action);out.number(state.installed?1:0);out.number(state.autostart?1:0);out.text(state.message);break;}
            default:throw npm::Error("BT007","Management adapter unavailable for this operation");
            }
            return response(frame,out.data);
        }catch(const std::exception& error){Writer failure;failure.number(1);std::string text=error.what();if(text.size()>4096)text.resize(4096);failure.text(text);return response(frame,failure.data,true);}
    }
};
}
#endif
