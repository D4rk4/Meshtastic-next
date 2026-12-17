"""Exercise the actual M9 bounded journal against an injectable in-memory filesystem."""

import os
import shlex
import subprocess
import tempfile
from pathlib import Path

root = Path(__file__).resolve().parents[5]
source = (root / "src/MessageStore.cpp").read_text()
start = source.index("namespace\n{\nconstexpr size_t M9_HISTORY_CAPACITY")
end = source.index("} // namespace\n#endif", start) + len("} // namespace")
body = source[start:end]
prologue = r"""
#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <new>
#include <random>
#include <string>
#include <vector>
#define M9_SLINT 1
#define ENABLE_MESSAGE_PERSISTENCE 1
#define MAX_MESSAGE_SIZE 234
#define MAX_MESSAGES_SAVED 20
#define MESSAGE_TEXT_POOL_SIZE ((MAX_MESSAGES_SAVED+1)*MAX_MESSAGE_SIZE)
#define FILE_O_READ "r"
#define FILE_O_WRITE "w"
#define FILE_APPEND "a"
#define MALLOC_CAP_SPIRAM 1
#define MALLOC_CAP_8BIT 2
#define LOG_ERROR(...) ((void)0)
void *heap_caps_calloc(size_t n,size_t size,int){return std::calloc(n,size);}
using byte=uint8_t;
enum class AckStatus:uint8_t{NONE,ACKED,NACKED,TIMEOUT,RELAYED};
enum class MessageType:uint8_t{BROADCAST,DM_TO_US};
struct StoredMessage { uint32_t packetId=0,timestamp=0,sender=0,dest=UINT32_MAX; uint16_t textLength=0;
 uint16_t textOffset=0;uint8_t channelIndex=0;bool isBootRelative=false,xeddsaSigned=false;
 AckStatus ackStatus=AckStatus::NONE;MessageType type=MessageType::BROADCAST; };
struct M9ImportedMessage {uint32_t timestamp=0,sender=0,dest=0;uint8_t channel=0,status=0;std::string text;};
struct M9HistoryEntry {uint32_t timestamp=0,sender=0,dest=0,packetId=0;uint8_t channel=0;AckStatus status=AckStatus::NONE;
 bool isBootRelative=false,xeddsaSigned=false;const char *text=nullptr;size_t textLength=0;};
struct M9ChatSummary {uint32_t id=0,timestamp=0;bool isBootRelative=false;char snippet[65]{};};
bool powerSafe=true; bool powerHAL_isPowerLevelSafe(){return powerSafe;}
int lockValue;int *spiLock=&lockValue;bool locked=false;
namespace concurrency { struct LockGuard { explicit LockGuard(int*){assert(!locked);locked=true;} ~LockGuard(){locked=false;} }; }
using Blob=std::vector<uint8_t>;
struct FakeFilesystem { std::map<std::string,std::shared_ptr<Blob>> data; long failAfter=-1; unsigned writeCalls=0;bool failRename=false,failOpen=false;std::string failRemove;
 bool exists(const char *p){return data.count(p);}
 bool remove(const char *p){return failRemove==p?false:data.erase(p)>0;}
 struct File open(const char*,const char*);
};
struct File {
 std::shared_ptr<Blob> bytes;size_t pos=0;bool writeable=false;FakeFilesystem *fs=nullptr;
 explicit operator bool() const{return bool(bytes);}
 size_t size()const{return bytes?bytes->size():0;}
 size_t position()const{return pos;}
 bool seek(size_t at){if(!bytes||at>bytes->size())return false;pos=at;return true;}
 size_t read(uint8_t *dst,size_t n){if(!bytes)return 0;n=std::min(n,bytes->size()-pos);if(n)std::memcpy(dst,bytes->data()+pos,n);pos+=n;return n;}
 size_t readBytes(char *dst,size_t n){return read(reinterpret_cast<uint8_t*>(dst),n);}
 size_t write(const uint8_t *src,size_t n){if(!bytes||!writeable)return 0;++fs->writeCalls;size_t actual=n;if(fs->failAfter>=0){actual=std::min(n,size_t(fs->failAfter));fs->failAfter-=actual;}
  if(pos+actual>bytes->size())bytes->resize(pos+actual);if(actual)std::memcpy(bytes->data()+pos,src,actual);pos+=actual;return actual;}
 void flush(){}void close(){bytes.reset();}
};
File FakeFilesystem::open(const char *p,const char *mode){
 if(failOpen)return {};
 auto it=data.find(p);bool writing=*mode!='r';if(*mode=='w'){data[p]=std::make_shared<Blob>();it=data.find(p);}
 else if(*mode=='a'&&it==data.end()){data[p]=std::make_shared<Blob>();it=data.find(p);}
 if(it==data.end())return {};File f;f.bytes=it->second;f.writeable=writing;f.fs=this;f.pos=*mode=='a'?f.size():0;return f;
}
FakeFilesystem fakeFs;
#define FSCom fakeFs
bool renameFile(const char *from,const char *to){assert(!locked);if(fakeFs.failRename||!fakeFs.exists(from))return false;auto b=fakeFs.data[from];fakeFs.data.erase(from);fakeFs.data[to]=b;return true;}
struct SafeFile {std::string target,temp;File file;
 SafeFile(const char*p,bool):target(p),temp(target+".test-tmp"),file(fakeFs.open(temp.c_str(),FILE_O_WRITE)){}
 size_t write(const uint8_t*p,size_t n){return file.write(p,n);}bool close(){file.flush();file.close();return renameFile(temp.c_str(),target.c_str());}};
"""
methods = r"""
static char pool[MESSAGE_TEXT_POOL_SIZE]{};static char *g_messagePool=pool;static size_t g_poolWritePos=0;
static constexpr size_t M9_TEXT_SLOTS=MAX_MESSAGES_SAVED+1;static bool g_m9TextSlots[M9_TEXT_SLOTS]{};
static void resetMessagePool(){std::memset(pool,0,sizeof(pool));g_poolWritePos=0;std::fill(g_m9TextSlots,g_m9TextSlots+M9_TEXT_SLOTS,false);}
static uint16_t storeTextInPool(const char *s,size_t n){assert(g_poolWritePos+MAX_MESSAGE_SIZE<=sizeof(pool));auto p=g_poolWritePos;
 std::memcpy(pool+p,s,n);pool[p+n]=0;g_m9TextSlots[p/MAX_MESSAGE_SIZE]=true;g_poolWritePos+=MAX_MESSAGE_SIZE;return p;}
static const char *getTextFromPool(uint16_t p){return pool+p;}
struct NodeDB {uint32_t getNodeNum()const{return 10;}};static NodeDB nodeDb;static NodeDB *nodeDB=&nodeDb;
static bool g_messageStoreHasUnsavedChanges=false;static uint32_t g_lastAutoSaveMs=0;
namespace Time { uint32_t getMillis(){return 100;} }
class MessageStore {
 public:std::deque<StoredMessage> liveMessages;std::string filename="public";unsigned revisions=0;mutable unsigned visibilityChecks=0;
 bool isMessageVisible(const StoredMessage&m)const{++visibilityChecks;return m.sender!=99;}void changed(){++revisions;}
 bool pruneHiddenMessages(){return false;}void saveToFlash(){}void loadFromFlash();void clearAllMessages();
 void visitM9Chats(void*,void(*)(void*,const M9ChatSummary&))const;
 void visitM9History(uint32_t,void*,void(*)(void*,const M9HistoryEntry&))const;
 bool deleteM9Chat(uint32_t);bool clearM9Chats();bool containsM9Message(const M9ImportedMessage&)const;
 bool importM9Messages(const std::vector<M9ImportedMessage>&);
};
"""
tests = r"""
static M9ImportedMessage imported(unsigned i,unsigned peer,const std::string &text){return {i,peer,10,0,1,text};}
static void record(M9History &h,unsigned i,unsigned peer,const std::string &text){
 StoredMessage m;m.timestamp=i;m.sender=peer;m.dest=10;m.textLength=text.size();m.packetId=i;
 h.remember(m,text.c_str());assert(h.flushOne());
}
static std::string value(const M9History &h,size_t i){const auto&r=h.entry(i);return std::string(r.text,r.frame.length);}
struct ModelRow {uint32_t stamp,sender,dest,packet;uint8_t channel,status;std::string text;};
static uint32_t chat(const ModelRow&r){return r.dest==0||r.dest==UINT32_MAX?r.channel:r.sender==10?r.dest:r.sender;}
static void check(const M9History&h,const std::vector<ModelRow>&model){
 assert(h.size()==model.size());
 for(size_t i=0;i<model.size();++i){const auto &row=h.entry(i);const auto &expected=model[i];
  assert(row.frame.timestamp==expected.stamp&&row.frame.sender==expected.sender&&row.frame.dest==expected.dest&&
         row.frame.packetId==expected.packet&&row.frame.channel==expected.channel&&row.frame.status==expected.status&&
         value(h,i)==expected.text);}
}
static void chaos(){
 constexpr uint32_t own=10;std::mt19937 rng(0x91c3);
 for(unsigned round=0;round<4;++round){
  const auto path="chaos-"+std::to_string(round);auto h=std::make_unique<M9History>();
  assert(h->load(path,own)==M9History::Load::Missing&&h->flushOne());std::vector<ModelRow> model;
  for(unsigned step=1;step<=800;++step){
   const auto action=rng()%10,peer=20+rng()%5;const uint8_t channel=rng()%3;
   if(action<5){
    StoredMessage m;m.timestamp=round*10000+step;m.sender=peer;m.dest=own;m.channelIndex=channel;m.packetId=m.timestamp;
    std::string text=std::to_string(m.timestamp)+std::string(rng()%30,'x');m.textLength=text.size();
    h->remember(m,text.c_str());
    if(rng()%15==0){fakeFs.failAfter=3;assert(!h->flushOne());fakeFs.failAfter=-1;
     h=std::make_unique<M9History>();assert(h->load(path,own)==M9History::Load::Ready);assert(h->flushOne());
    }else{assert(h->flushOne());model.push_back({m.timestamp,m.sender,m.dest,m.packetId,m.channelIndex,uint8_t(m.ackStatus),text});}
   }else if(action==5){
    assert(h->operation(M9Event::DeleteChat,peer,own));std::erase_if(model,[&](const auto&r){return chat(r)==peer;});
   }else if(action==6){
    assert(h->operation(M9Event::DeleteNode,peer,own));std::erase_if(model,[&](const auto&r){return r.sender==peer||(r.dest!=UINT32_MAX&&r.dest!=0&&chat(r)==peer);});
   }else if(action==7){
    assert(h->operation(M9Event::Clear,0,own));model.clear();
   }else if(action==8){
    auto a=imported(round*10000+step,peer,"old-"+std::to_string(step));std::vector<const M9ImportedMessage*> v{&a};
    if(rng()%5==0){const auto old=model;fakeFs.failRename=true;assert(!h->import(v,own));fakeFs.failRename=false;check(*h,old);}
    else {assert(h->import(v,own));model.insert(model.begin(),{a.timestamp,a.sender,a.dest,0,a.channel,uint8_t(AckStatus::ACKED),a.text});}
   }else{
    powerSafe=false;assert(!h->operation(M9Event::Clear,0,own));powerSafe=true;
   }
   check(*h,model);
   if(step%47==0){h=std::make_unique<M9History>();assert(h->load(path,own)==M9History::Load::Ready);check(*h,model);}
  }
 }
 std::puts("M9 journal chaos seed=0x91c3, 3200 actions passed");
}
int main(){
 static_assert(M9_HISTORY_IMPORT_LIMIT==180);
 constexpr uint32_t own=10;
 M9History h;assert(h.load("old",own)==M9History::Load::Missing);assert(h.ready()&&!h.durable());assert(h.flushOne());assert(h.durable());
 const auto utf8=std::string(218,'a')+"\xc3\xa9";record(h,1,20,utf8);
 const auto longest=std::string(229,'b')+"\xf0\x9f\x8c\x8d";assert(longest.size()==233);record(h,2,21,longest);
 M9History restored;assert(restored.load("old",own)==M9History::Load::Ready);assert(restored.size()==2&&value(restored,0)==utf8&&value(restored,1)==longest);
 auto before=fakeFs.data["old.m9a"]->size();StoredMessage failed;failed.timestamp=3;failed.sender=22;failed.dest=10;failed.textLength=4;failed.packetId=3;
 h.remember(failed,"oops");fakeFs.failAfter=5;assert(!h.flushOne());assert(!h.durable());fakeFs.failAfter=-1;
 M9History afterCrash;assert(afterCrash.load("old",own)==M9History::Load::Ready);assert(afterCrash.size()==2&&!afterCrash.durable());
 assert(afterCrash.flushOne());assert(afterCrash.durable()&&fakeFs.data["old.m9a"]->size()==before);
 record(afterCrash,4,22,"good");M9History afterRepair;assert(afterRepair.load("old",own)==M9History::Load::Ready);
 assert(afterRepair.size()==3&&value(afterRepair,0)==utf8&&value(afterRepair,2)=="good");
 assert(afterRepair.operation(M9Event::DeleteChat,21,own));M9History afterDelete;assert(afterDelete.load("old",own)==M9History::Load::Ready);
 assert(afterDelete.size()==2&&afterDelete.entry(0).frame.sender==20&&afterDelete.entry(1).frame.sender==22);
 assert(afterDelete.operation(M9Event::Clear,0,own));M9History afterClear;assert(afterClear.load("old",own)==M9History::Load::Ready&&afterClear.size()==0);
 M9History clock;assert(clock.load("clock",own)==M9History::Load::Missing&&clock.flushOne());
 StoredMessage relative;relative.sender=20;relative.dest=10;relative.textLength=4;relative.timestamp=50;relative.isBootRelative=true;
 clock.remember(relative,"time");assert(clock.flushOne());
 StoredMessage unknown=relative;unknown.timestamp=0;clock.remember(unknown,"zero");assert(clock.flushOne());
 StoredMessage stale=relative;stale.timestamp=40;clock.remember(stale,"past",false);assert(clock.flushOne());
 assert(clock.upgrade(1000,100));assert(clock.entry(0).frame.timestamp==950&&!(clock.entry(0).frame.flags&M9_BOOT_RELATIVE));
 assert(clock.entry(1).frame.timestamp==0&&(clock.entry(1).frame.flags&M9_BOOT_RELATIVE));
 assert(clock.entry(2).frame.timestamp==40&&(clock.entry(2).frame.flags&M9_BOOT_RELATIVE));
 fakeFs.failAfter=3;assert(!clock.flushOne());fakeFs.failAfter=-1;assert(clock.flushOne()&&clock.durable());
 M9History clockReload;assert(clockReload.load("clock",own)==M9History::Load::Ready);
 assert(clockReload.entry(0).frame.timestamp==950&&!(clockReload.entry(0).frame.flags&M9_BOOT_RELATIVE));
 assert(clockReload.entry(1).frame.timestamp==0&&clockReload.entry(2).frame.timestamp==40&&!clockReload.upgrade(1100,200));
 M9History acknowledgements;assert(acknowledgements.load("acks",own)==M9History::Load::Missing&&acknowledgements.flushOne());
 StoredMessage sent;sent.sender=own;sent.dest=20;sent.packetId=10;sent.timestamp=10;sent.textLength=4;
 acknowledgements.remember(sent,"sent");auto writes=fakeFs.writeCalls;
 assert(acknowledgements.acknowledge(10,20,false,own)&&fakeFs.writeCalls==writes);assert(acknowledgements.flushOne());
 sent.packetId=11;sent.timestamp=11;acknowledgements.remember(sent,"sent");assert(acknowledgements.flushOne());
 writes=fakeFs.writeCalls;assert(acknowledgements.acknowledge(11,20,true,own)&&!acknowledgements.durable()&&fakeFs.writeCalls==writes);
 fakeFs.failAfter=3;assert(!acknowledgements.flushOne());fakeFs.failAfter=-1;
 assert(acknowledgements.flushOne()&&acknowledgements.durable());
 M9History ackReload;assert(ackReload.load("acks",own)==M9History::Load::Ready&&ackReload.size()==2);
 assert(ackReload.entry(0).frame.status==uint8_t(AckStatus::ACKED)&&ackReload.entry(1).frame.status==uint8_t(AckStatus::NACKED));
 M9History migrated;assert(migrated.load("migration",own)==M9History::Load::Missing);StoredMessage m;m.sender=20;m.dest=10;m.textLength=3;m.timestamp=9;
 migrated.remember(m,"old");fakeFs.failAfter=2;assert(!migrated.flushOne());fakeFs.failAfter=-1;
 M9History migrationFailure;assert(migrationFailure.load("migration",own)==M9History::Load::Missing);
 assert(migrated.flushOne());M9History migratedReload;assert(migratedReload.load("migration",own)==M9History::Load::Ready&&migratedReload.size()==1&&value(migratedReload,0)=="old");
 M9History imp;assert(imp.load("import",own)==M9History::Load::Missing);assert(imp.flushOne());record(imp,500,40,"existing");
 auto a=imported(1,20,"early"),b=imported(2,20,utf8);std::vector<const M9ImportedMessage*> selected{&a,&b};
 const auto original=*fakeFs.data["import.m9a"];fakeFs.failRename=true;assert(!imp.import(selected,own));assert(imp.size()==1&&*fakeFs.data["import.m9a"]==original);
 fakeFs.failRename=false;assert(imp.import(selected,own));assert(imp.size()==3&&value(imp,0)=="early"&&value(imp,1)==utf8&&value(imp,2)=="existing");
 M9History importReload;assert(importReload.load("import",own)==M9History::Load::Ready&&importReload.size()==3&&value(importReload,0)=="early"&&value(importReload,1)==utf8);
 M9History rolling;assert(rolling.load("roll",own)==M9History::Load::Missing);assert(rolling.flushOne());
 for(unsigned i=1;i<=450;++i)record(rolling,i,20+i%3,std::string(233,char('A'+i%26)));
 assert(rolling.size()>=100&&rolling.size()<=M9_HISTORY_CAPACITY);
 assert(fakeFs.data["roll.m9a"]->size()<=M9_HISTORY_SEGMENT_SIZE&&fakeFs.data["roll.m9b"]->size()<=M9_HISTORY_SEGMENT_SIZE);
 M9History rollReload;assert(rollReload.load("roll",own)==M9History::Load::Ready&&rollReload.size()==rolling.size());
 for(size_t i=0;i<rolling.size();++i)assert(rollReload.entry(i).frame.timestamp==rolling.entry(i).frame.timestamp&&value(rollReload,i)==value(rolling,i));
 assert(rollReload.acknowledge(450,20,false,own)==false);
 assert(rollReload.operation(M9Event::DeleteChat,21,own));M9History rollDeleted;assert(rollDeleted.load("roll",own)==M9History::Load::Ready);
 for(size_t i=0;i<rollDeleted.size();++i)assert(m9Conversation(rollDeleted.entry(i).frame,own)!=21);
 MessageStore store;assert(g_m9History.load("public",own)==M9History::Load::Missing);assert(g_m9History.flushOne());
 for(unsigned i=1;i<=130;++i)record(g_m9History,i,20,std::to_string(i));
 record(g_m9History,131,21,std::string(63,'z')+"\xf0\x9f\x8c\x8d");
 std::vector<std::string> messages;
 store.visitM9History(20,&messages,[](void *ctx,const M9HistoryEntry&e){static_cast<std::vector<std::string>*>(ctx)->emplace_back(e.text,e.textLength);});
 assert(messages.size()==100&&messages.front()=="31"&&messages.back()=="130");
 std::vector<M9ChatSummary> chats;
 store.visitM9Chats(&chats,[](void *ctx,const M9ChatSummary&s){static_cast<std::vector<M9ChatSummary>*>(ctx)->push_back(s);});
 assert(chats.size()==2&&chats[0].id==21&&std::string(chats[0].snippet)==std::string(63,'z')&&chats[1].id==20);
 assert(store.deleteM9Chat(20));messages.clear();
 store.visitM9History(20,&messages,[](void *ctx,const M9HistoryEntry&e){static_cast<std::vector<std::string>*>(ctx)->emplace_back(e.text,e.textLength);});
 assert(messages.empty());fakeFs.data["public"]=std::make_shared<Blob>(3,42);
 fakeFs.failRename=true;assert(!store.clearM9Chats());fakeFs.failRename=false;assert(g_m9History.size()==1);
 fakeFs.failRemove="public.m9a";assert(!store.clearM9Chats());assert(fakeFs.exists("public.m9clear"));
 MessageStore interrupted;interrupted.filename="public";interrupted.loadFromFlash();assert(interrupted.liveMessages.empty());
 fakeFs.failRemove.clear();interrupted.loadFromFlash();assert(interrupted.liveMessages.empty()&&!fakeFs.exists("public.m9clear"));
 assert(!fakeFs.exists("public")&&!fakeFs.exists("public.m9a")&&!fakeFs.exists("public.m9b"));
 assert(store.clearM9Chats()&&g_m9History.size()==0);
 record(g_m9History,300,20,"reset");store.clearAllMessages();
 assert(g_m9History.size()==0&&!fakeFs.exists("public.m9clear"));
 MessageStore visibility;visibility.filename="visibility";
 assert(g_m9History.load(visibility.filename,own)==M9History::Load::Missing&&g_m9History.flushOne());
 for(unsigned i=1;i<=100;++i)record(g_m9History,i,20,"peer");
 StoredMessage broadcast;broadcast.sender=20;broadcast.dest=UINT32_MAX;broadcast.channelIndex=0;broadcast.textLength=4;
 g_m9History.remember(broadcast,"shown");assert(g_m9History.flushOne());
 broadcast.sender=99;g_m9History.remember(broadcast,"hide");assert(g_m9History.flushOne());
 chats.clear();visibility.visitM9Chats(&chats,[](void *ctx,const M9ChatSummary&s){static_cast<std::vector<M9ChatSummary>*>(ctx)->push_back(s);});
 assert(chats.size()==2&&chats[0].id==0&&std::string(chats[0].snippet)=="show"&&chats[1].id==20);
 assert(visibility.visibilityChecks==3);
 MessageStore oldStore;oldStore.filename="old-snapshot";
 M9LegacyMessageRecord oldRecord{};oldRecord.timestamp=123;oldRecord.sender=20;oldRecord.dest=10;
 std::memcpy(oldRecord.text,"legacy",6);oldRecord.textLength=6;
 Blob oldDisk(1+sizeof(oldRecord));oldDisk[0]=1;std::memcpy(oldDisk.data()+1,&oldRecord,sizeof(oldRecord));
 fakeFs.data["old-snapshot"]=std::make_shared<Blob>(oldDisk);
 fakeFs.failAfter=2;oldStore.loadFromFlash();fakeFs.failAfter=-1;
 assert(*fakeFs.data["old-snapshot"]==oldDisk&&!fakeFs.exists("old-snapshot.m9a"));
 assert(oldStore.liveMessages.size()==1&&std::string(getTextFromPool(oldStore.liveMessages[0].textOffset))=="legacy");
 oldStore.loadFromFlash();assert(fakeFs.exists("old-snapshot.m9a")&&*fakeFs.data["old-snapshot"]==oldDisk);
 oldStore.loadFromFlash();assert(oldStore.liveMessages.size()==1&&oldStore.liveMessages[0].timestamp==123&&
                                std::string(getTextFromPool(oldStore.liveMessages[0].textOffset))=="legacy");
 MessageStore api;api.filename="import-api";assert(g_m9History.load(api.filename,own)==M9History::Load::Missing&&g_m9History.flushOne());
 std::vector<M9ImportedMessage> batch;
 for(unsigned i=1;i<=180;++i)batch.push_back(imported(i,20,std::string(228,'q')+"\xf0\x9f\x8c\x8d"));
 assert(api.importM9Messages(batch)&&g_m9History.size()==180&&api.liveMessages.size()==20);
 const auto revision=api.revisions;assert(api.importM9Messages(batch)&&api.revisions==revision);
 messages.clear();api.visitM9History(20,&messages,[](void *ctx,const M9HistoryEntry&e){static_cast<std::vector<std::string>*>(ctx)->emplace_back(e.text,e.textLength);});
 assert(messages.size()==100&&messages[0]==batch[80].text&&messages.back()==batch[179].text);
 auto rejected=std::vector<M9ImportedMessage>{imported(181,21,"failed")};fakeFs.failRename=true;
 assert(!api.importM9Messages(rejected)&&g_m9History.size()==180);fakeFs.failRename=false;
 M9History apiReload;assert(apiReload.load(api.filename,own)==M9History::Load::Ready&&apiReload.size()==180);
 chaos();
 std::puts("M9 journal recovery, migration, import, deletion and rolling bounds passed");
}
"""


def extract(signature):
    position = source.index(signature)
    opening = source.index("{", position)
    depth, i = 1, opening + 1
    while depth:
        depth += (source[i] == "{") - (source[i] == "}")
        i += 1
    return source[position:i]


with tempfile.TemporaryDirectory(prefix="m9-history-store-") as temporary:
    cpp = Path(temporary) / "test.cpp"
    binary = Path(temporary) / "test"
    cpp.write_text(
        prologue
        + body
        + methods
        + extract("static StoredMessage m9StoredMessage(")
        + "\n"
        + extract("static void m9RebuildLive(")
        + "\n"
        + extract("struct __attribute__((packed)) StoredMessageRecord")
        + ";\n"
        + extract("struct __attribute__((packed)) M9LegacyMessageRecord")
        + ";\n"
        + extract("static inline bool readM9LegacyMessageRecord(")
        + "\n"
        + extract("static inline bool readMessageRecord(")
        + "\n"
        + extract("bool MessageStore::containsM9Message(")
        + "\n"
        + extract("bool MessageStore::importM9Messages(")
        + "\n"
        + extract("void MessageStore::visitM9Chats(")
        + "\n"
        + extract("void MessageStore::visitM9History(")
        + "\n"
        + extract("bool MessageStore::deleteM9Chat(")
        + "\n"
        + extract("bool MessageStore::clearM9Chats(")
        + "\n"
        + extract("void MessageStore::clearAllMessages()")
        + "\n"
        + extract("void MessageStore::loadFromFlash()")
        + "\n"
        + tests
    )
    compiler = shlex.split(os.environ.get("CXX", "c++"))
    subprocess.run(
        compiler
        + [
            "-std=c++20",
            "-Wall",
            "-Wextra",
            "-Werror",
            "-fsanitize=address,undefined",
            "-fno-sanitize-recover=all",
            str(cpp),
            "-o",
            str(binary),
        ],
        check=True,
    )
    subprocess.run([str(binary)], check=True)
