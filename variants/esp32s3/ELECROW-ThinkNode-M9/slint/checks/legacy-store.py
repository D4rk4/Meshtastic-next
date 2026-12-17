"""Pin M9 import timestamps, capacity, text-slot ownership and atomic failure handling.

Unknown legacy timestamps must not acquire the current boot date, and a full
store must reject new messages without changing existing data. Fixed text slots
must also preserve surviving messages when new ones arrive or others are deleted.
The harness executes the real MessageStore methods against a simulated atomic file.
"""

import os
import shlex
import subprocess
import tempfile
from pathlib import Path

root = Path(__file__).resolve().parents[5]
source = (root / "src/MessageStore.cpp").read_text()


def extract(signature):
    start = source.index(signature)
    opening = source.index("{", start)
    depth = 1
    i = opening + 1
    while depth:
        if source[i] == "{":
            depth += 1
        elif source[i] == "}":
            depth -= 1
        i += 1
    return source[start:i]


record = source[source.index("struct __attribute__((packed)) StoredMessageRecord") :]
record = record[: record.index("\n};") + 3]
old_record = source[
    source.index("struct __attribute__((packed)) M9LegacyMessageRecord") :
]
old_record = old_record[: old_record.index("\n};") + 3]
prologue = r"""
#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <deque>
#include <random>
#include <string>
#include <vector>
#define M9_SLINT 1
#define FSCom 1
#define MAX_MESSAGES_SAVED 20
#define MAX_MESSAGE_SIZE 234
#define MESSAGE_TEXT_POOL_SIZE ((MAX_MESSAGES_SAVED + 1) * MAX_MESSAGE_SIZE)
enum class MessageType : uint8_t { BROADCAST, DM_TO_US };
enum class AckStatus : uint8_t { NONE, ACKED, NACKED, TIMEOUT, RELAYED };
struct StoredMessage {
 uint32_t packetId=0,timestamp=0,sender=0; uint8_t channelIndex=0; uint32_t dest=UINT32_MAX;
 MessageType type=MessageType::BROADCAST; bool isBootRelative=false; AckStatus ackStatus=AckStatus::NONE;
 uint16_t textOffset=0,textLength=0; bool xeddsaSigned=false;
};
struct M9ImportedMessage { uint32_t timestamp=0,sender=0,dest=0; uint8_t channel=0,status=0; std::string text; };
static char pool[MESSAGE_TEXT_POOL_SIZE]{}; static char *g_messagePool=pool; static size_t g_poolWritePos=0;
static constexpr size_t M9_HISTORY_IMPORT_LIMIT=180,M9_HISTORY_CAPACITY=384;
enum class M9Event { DeleteOne, DeleteNode };
struct HistoryStub {
 bool ready()const{return false;} size_t size()const{return 0;}
 void remember(const StoredMessage&,const char*){}
 bool contains(const M9ImportedMessage&)const{return false;}
 bool import(const std::vector<const M9ImportedMessage*>&,uint32_t){return false;}
 bool upgrade(uint32_t,uint32_t){return false;}
 uint32_t oldest(unsigned,uint32_t,uint32_t)const{return 0;}
 bool operation(M9Event,uint32_t,uint32_t){return false;}
} g_m9History;
static const char *getTextFromPool(uint16_t offset){return g_messagePool+offset;}
static void m9RebuildLive(std::deque<StoredMessage>&){}
static bool g_messageStoreHasUnsavedChanges=false; static uint32_t g_lastAutoSaveMs=0;
static bool powerSafe=true; bool powerHAL_isPowerLevelSafe(){return powerSafe;}
struct NodeDB { uint32_t getNodeNum(){return 10;} }; static NodeDB db; static NodeDB *nodeDB=&db;
enum class RTCQuality { RTCQualityDevice };
static uint32_t rtcNow=1700000000, uptime=100;
uint32_t getValidTime(RTCQuality,bool){return rtcNow;}
namespace Time { uint32_t getMillis(){return 123;} uint32_t getUptimeSecs(){return uptime;} }
static int lockValue=0; static int *spiLock=&lockValue;
namespace concurrency { struct LockGuard { explicit LockGuard(int*){} }; }
namespace memaudit { void set(const char*,size_t){} }
#define LOG_ERROR(...) ((void)0)
static bool failWrite=false,failClose=false; static std::vector<uint8_t> disk{9,8,7}; static unsigned closeCalls=0;
struct File {
 std::vector<uint8_t> bytes;size_t position=0;
 size_t readBytes(char *out,size_t count){count=std::min(count,bytes.size()-position);std::memcpy(out,bytes.data()+position,count);position+=count;return count;}
};
struct SafeFile {
 std::vector<uint8_t> temp;
 SafeFile(const char*,bool atomic){assert(atomic);}
 size_t write(const uint8_t *p,size_t n){if(failWrite)return 0;temp.insert(temp.end(),p,p+n);return n;}
 bool close(){++closeCalls;if(failClose)return false;disk=temp;return true;}
};
class MessageStore {
 public:
 std::deque<StoredMessage> liveMessages; std::string filename="test"; unsigned revisions=0;
 const std::deque<StoredMessage>& getLiveMessages() const {return liveMessages;}
 void addLiveMessage(StoredMessage&&);
 void addLiveMessage(const StoredMessage&);
 bool containsM9Message(const M9ImportedMessage&) const;
 bool importM9Messages(const std::vector<M9ImportedMessage>&);
 bool deleteM9Chat(uint32_t){return false;}
 void upgradeBootRelativeTimestamps();
 void deleteOldestMessage();
 void deleteOldestMessageInChannel(uint8_t);
 void deleteOldestMessageWithPeer(uint32_t);
 void deleteAllMessagesInChannel(uint8_t);
 void deleteAllMessagesWithPeer(uint32_t);
 void deleteAllMessagesFromNode(uint32_t);
 bool pruneHiddenMessages();
 void saveToFlash() {}
 bool isMessageVisible(const StoredMessage&m) const {return m.sender!=99;}
 void changed(){++revisions;}
};
MessageStore messageStore;
"""
tests = r"""
static void reset(MessageStore &s){
 s.liveMessages.clear();s.revisions=0;std::memset(pool,0,sizeof(pool));g_messagePool=pool;g_poolWritePos=0;
 std::fill(g_m9TextSlots,g_m9TextSlots+M9_TEXT_SLOTS,false);
 disk={9,8,7};failWrite=failClose=false;powerSafe=true;closeCalls=0;
}
static void existing(MessageStore&s,const char*text,uint32_t stamp){
 const size_t n=std::strlen(text);StoredMessage m;m.timestamp=stamp;m.sender=10;m.dest=UINT32_MAX;
 m.textOffset=storeTextInPool(text,n);assert(m.textOffset!=UINT16_MAX);m.textLength=n;
 s.liveMessages.push_back(m);
}
static std::string text(const StoredMessage&m){return std::string(pool+m.textOffset,m.textLength);}
struct Expected {uint32_t timestamp,sender,dest;uint8_t channel;std::string value;};
static void append(MessageStore&s,const Expected &v){
 StoredMessage m;m.timestamp=v.timestamp;m.sender=v.sender;m.dest=v.dest;m.channelIndex=v.channel;
 m.type=v.dest==UINT32_MAX?MessageType::BROADCAST:MessageType::DM_TO_US;
 m.textOffset=storeTextInPool(v.value.data(),v.value.size());assert(m.textOffset!=UINT16_MAX);
 m.textLength=v.value.size();s.addLiveMessage(std::move(m));
}
static void checkSlots(const MessageStore&s,const std::deque<Expected>&expected){
 assert(s.liveMessages.size()==expected.size());bool used[M9_TEXT_SLOTS]{};
 for(size_t i=0;i<expected.size();++i){
  const auto &m=s.liveMessages[i];assert(m.timestamp==expected[i].timestamp&&text(m)==expected[i].value);
  assert(m.textOffset%MAX_MESSAGE_SIZE==0&&m.textOffset<M9_TEXT_SLOTS*MAX_MESSAGE_SIZE);
  used[m.textOffset/MAX_MESSAGE_SIZE]=true;
 }
 for(size_t i=0;i<M9_TEXT_SLOTS;++i)assert(g_m9TextSlots[i]==used[i]);
}
static void slotChaos(MessageStore&s){
 reset(s);std::deque<Expected> expected;std::mt19937 rng(0x5eed);
 for(uint32_t step=0;step<5000;++step){
  const auto action=rng()%9;const uint8_t channel=rng()%3;const uint32_t peer=20+rng()%4;
  if(action<4){
   const auto sender=rng()%7==0?99U:20U+rng()%4;const auto dest=rng()%2?UINT32_MAX:10U;
   Expected v{step+1,uint32_t(sender),uint32_t(dest),channel,std::string(rng()%220,char('A'+rng()%26))};
   append(s,v);if(expected.size()==MAX_MESSAGES_SAVED)expected.pop_front();expected.push_back(v);
  }else if(action==4){
   s.deleteOldestMessage();if(!expected.empty())expected.pop_front();
  }else if(action==5){
   s.deleteOldestMessageInChannel(channel);
   auto it=std::find_if(expected.begin(),expected.end(),[&](const auto &v){return v.dest==UINT32_MAX&&v.channel==channel;});
   if(it!=expected.end())expected.erase(it);
  }else if(action==6){
   s.deleteAllMessagesInChannel(channel);
   std::erase_if(expected,[&](const auto &v){return v.dest==UINT32_MAX&&v.channel==channel;});
  }else if(action==7){
   s.deleteAllMessagesWithPeer(peer);
   std::erase_if(expected,[&](const auto &v){return v.dest!=UINT32_MAX&&(v.sender==10?v.dest:v.sender)==peer;});
  }else{
   s.pruneHiddenMessages();std::erase_if(expected,[](const auto &v){return v.sender==99;});
  }
  checkSlots(s,expected);
 }
}
int main(){
 MessageStore &s=messageStore;reset(s);existing(s,"existing",100);
 std::vector<M9ImportedMessage> m={{1,20,10,0,1,"old one"},{2,10,UINT32_MAX,1,4,"old two"}};
 assert(s.importM9Messages(m));assert(s.liveMessages.size()==3);assert(text(s.liveMessages[0])=="old one");
 assert(text(s.liveMessages[1])=="old two"&&text(s.liveMessages[2])=="existing");
 assert(s.liveMessages[1].ackStatus==AckStatus::ACKED);assert(s.containsM9Message(m[0]));
 assert(disk.size()==1+3*sizeof(StoredMessageRecord)&&disk[0]==3&&s.revisions==1);
 auto before=disk;assert(s.importM9Messages(m));assert(disk==before&&s.revisions==1);
 reset(s);existing(s,"existing",100);failWrite=true;before=disk;
 const auto originalPool=std::string(pool,sizeof(pool));
 const auto originalSlots=std::string(reinterpret_cast<const char*>(g_m9TextSlots),sizeof(g_m9TextSlots));
 const auto originalCursor=g_poolWritePos;
 assert(!s.importM9Messages(m));
 assert(s.liveMessages.size()==1&&text(s.liveMessages[0])=="existing"&&disk==before&&s.revisions==0&&closeCalls==0);
 assert(std::string(pool,sizeof(pool))==originalPool&&g_poolWritePos==originalCursor&&
        std::string(reinterpret_cast<const char*>(g_m9TextSlots),sizeof(g_m9TextSlots))==originalSlots);
 failWrite=false;failClose=true;assert(!s.importM9Messages(m));assert(s.liveMessages.size()==1&&disk==before&&s.revisions==0);
 failClose=false;powerSafe=false;assert(!s.importM9Messages(m));assert(s.liveMessages.size()==1&&disk==before);
 assert(std::string(pool,sizeof(pool))==originalPool&&g_poolWritePos==originalCursor&&
        std::string(reinterpret_cast<const char*>(g_m9TextSlots),sizeof(g_m9TextSlots))==originalSlots);
 reset(s);existing(s,"existing",100);s.liveMessages[0].textLength=100;assert(!s.importM9Messages(m));assert(disk==before);
 reset(s);existing(s,"existing",100);g_messagePool=nullptr;assert(!s.importM9Messages(m));assert(disk==before);g_messagePool=pool;
 reset(s);for(unsigned i=0;i<19;++i)existing(s,"x",i+10);
 assert(s.importM9Messages(m));assert(s.liveMessages.size()==20&&text(s.liveMessages.front())=="old two");
 assert(text(s.liveMessages.back())=="x");
 reset(s);existing(s,"existing",100);auto bad=m;bad[0].channel=8;assert(!s.importM9Messages(bad));assert(s.liveMessages.size()==1);
 reset(s);std::vector<M9ImportedMessage> unknown={{0,20,10,0,1,"unknown time"}};
 assert(s.importM9Messages(unknown));assert(s.liveMessages.size()==1);
 assert(s.liveMessages[0].timestamp==0&&!s.liveMessages[0].isBootRelative);
 StoredMessageRecord saved{};std::memcpy(&saved,disk.data()+1,sizeof(saved));
 assert(saved.timestamp==0&&!saved.isBootRelative);
 const auto unknownDisk=disk;const auto revision=s.revisions;
 s.upgradeBootRelativeTimestamps();
 assert(s.liveMessages[0].timestamp==0&&!s.liveMessages[0].isBootRelative&&s.revisions==revision);
 assert(s.containsM9Message(unknown[0])&&s.importM9Messages(unknown));
 assert(s.liveMessages.size()==1&&disk==unknownDisk&&s.revisions==revision);
 reset(s);const auto utf8=std::string(218,'a')+"\xc3\xa9";
 assert(utf8.size()==220);
 const std::vector<M9ImportedMessage> full={{42,20,10,0,1,utf8}};
 assert(s.importM9Messages(full)&&text(s.liveMessages[0])==utf8&&s.containsM9Message(full[0]));
 const auto fullRecord=disk;s.liveMessages.clear();resetMessagePool();
 File fullFile{{fullRecord.begin()+1,fullRecord.end()}};StoredMessage loaded;
 assert(readMessageRecord(fullFile,loaded)&&text(loaded)==utf8);
 reset(s);M9LegacyMessageRecord old{};old.timestamp=123;old.sender=20;old.dest=10;
 const auto oldText=std::string(218,'b');std::memcpy(old.text,oldText.data(),oldText.size());old.textLength=oldText.size();
 File oldFile{{reinterpret_cast<const uint8_t*>(&old),reinterpret_cast<const uint8_t*>(&old)+sizeof(old)}};
 StoredMessage migrated;assert(readM9LegacyMessageRecord(oldFile,migrated)&&text(migrated)==oldText&&migrated.timestamp==123);
 reset(s);existing(s,"boot time",50);s.liveMessages[0].isBootRelative=true;
 s.upgradeBootRelativeTimestamps();
 assert(s.liveMessages[0].timestamp==rtcNow-uptime+50&&!s.liveMessages[0].isBootRelative);
 reset(s);for(unsigned i=0;i<20;++i)existing(s,"x",i+10);
 const auto fullDisk=disk;const auto fullPool=std::string(pool,sizeof(pool));
 const std::vector<M9ImportedMessage> duplicate={{10,10,UINT32_MAX,0,1,"x"}};
 const std::vector<M9ImportedMessage> fresh={{999,20,10,0,1,"new"}};
 const std::vector<M9ImportedMessage> mixed={duplicate[0],fresh[0]};
 const std::vector<M9ImportedMessage> reverseMixed={fresh[0],duplicate[0]};
 const std::vector<M9ImportedMessage> ignored={{888,99,10,0,1,"ignored"}};
 assert(s.importM9Messages({})&&s.importM9Messages(duplicate)&&s.importM9Messages(ignored));
 assert(!s.importM9Messages(fresh)&&!s.importM9Messages(mixed)&&!s.importM9Messages(reverseMixed));
 assert(s.liveMessages.size()==20&&disk==fullDisk&&std::string(pool,sizeof(pool))==fullPool&&s.revisions==0);
 powerSafe=false;assert(s.importM9Messages(duplicate)&&!s.importM9Messages(fresh));
 assert(s.liveMessages.size()==20&&disk==fullDisk&&std::string(pool,sizeof(pool))==fullPool&&s.revisions==0);
 reset(s);std::vector<M9ImportedMessage> varied;
 for(unsigned i=0;i<20;++i)
  varied.push_back({i+1,20,10,0,1,i?std::string(219,char('A'+i)):std::string("x")});
 assert(s.importM9Messages(varied));assert(s.liveMessages.size()==20);
 const std::string next(219,'Z');StoredMessage incoming;
 incoming.textOffset=storeTextInPool(next.data(),next.size());incoming.textLength=next.size();
 s.addLiveMessage(std::move(incoming));assert(s.liveMessages.size()==20);
 for(unsigned i=0;i<19;++i)assert(text(s.liveMessages[i])==varied[i+1].text);
 assert(text(s.liveMessages.back())==next);
 auto savedDisk=disk;s.liveMessages.clear();resetMessagePool();
 File savedFile{{savedDisk.begin()+1,savedDisk.end()}};
 for(unsigned i=0;i<20;++i){StoredMessage item;assert(readMessageRecord(savedFile,item));s.liveMessages.push_back(item);}
 for(unsigned i=0;i<20;++i)assert(text(s.liveMessages[i])==varied[i].text);
 StoredMessage afterReload;afterReload.textOffset=storeTextInPool(next.data(),next.size());afterReload.textLength=next.size();
 s.addLiveMessage(std::move(afterReload));
 for(unsigned i=0;i<19;++i)assert(text(s.liveMessages[i])==varied[i+1].text);
 reset(s);existing(s,"shared",1);s.addLiveMessage(s.liveMessages.front());
 assert(s.liveMessages.size()==2);s.deleteOldestMessage();
 assert(s.liveMessages.size()==1&&text(s.liveMessages.front())=="shared");
 assert(g_m9TextSlots[s.liveMessages.front().textOffset/MAX_MESSAGE_SIZE]);
 s.deleteOldestMessage();assert(!g_m9TextSlots[0]);
 reset(s);std::vector<StoredMessage> pending;
 for(unsigned i=0;i<20;++i){
  StoredMessage item;const auto value=std::to_string(i);item.timestamp=i;
  item.textOffset=storeTextInPool(value.data(),value.size());item.textLength=value.size();pending.push_back(item);
 }
 for(auto it=pending.rbegin();it!=pending.rend();++it)s.addLiveMessage(*it);
 for(unsigned i=0;i<20;++i)assert(text(s.liveMessages[i])==std::to_string(19-i));
 reset(s);for(unsigned i=0;i<20;++i)existing(s,"kept",i+1);
 const auto scratch=storeTextInPool("first",5);const auto reused=storeTextInPool("next",4);
 assert(scratch==reused&&scratch!=UINT16_MAX);
 for(const auto &item:s.liveMessages)assert(text(item)=="kept");
 reset(s);append(s,{1,20,10,0,"incoming"});append(s,{2,10,20,0,"outgoing"});
 append(s,{3,21,10,0,"other"});append(s,{4,20,UINT32_MAX,0,"broadcast"});
 s.deleteOldestMessageWithPeer(20);assert(s.liveMessages.size()==3&&text(s.liveMessages.front())=="outgoing");
 s.deleteAllMessagesFromNode(20);assert(s.liveMessages.size()==1&&text(s.liveMessages.front())=="other");
 s.deleteAllMessagesWithPeer(21);assert(s.liveMessages.empty());
 assert(std::none_of(g_m9TextSlots,g_m9TextSlots+M9_TEXT_SLOTS,[](bool used){return used;}));
 std::fill(g_m9TextSlots,g_m9TextSlots+M9_TEXT_SLOTS,true);g_poolWritePos=220;
 resetMessagePool();assert(g_poolWritePos==0&&std::none_of(g_m9TextSlots,g_m9TextSlots+M9_TEXT_SLOTS,[](bool used){return used;}));
 slotChaos(s);
 std::puts("M9 MessageStore batch staging, dedup and atomic failure handling passed");
}
"""
with tempfile.TemporaryDirectory(prefix="m9-legacy-store-") as temporary:
    cpp = Path(temporary) / "test.cpp"
    binary = Path(temporary) / "test"
    slots = source[
        source.index("static constexpr size_t M9_TEXT_SLOTS") : source.index(
            "static void releaseM9TextSlot("
        )
    ]
    cpp.write_text(
        prologue
        + slots
        + extract("static void releaseM9TextSlot(")
        + "\n"
        + record
        + "\n"
        + old_record
        + "\n"
        + extract("static inline void resetMessagePool(")
        + "\n"
        + extract("static inline uint16_t storeTextInPool(")
        + "\n"
        + extract(
            "template <typename T> static inline void pushWithLimit(std::deque<T> &queue, const T &msg)"
        )
        + "\n"
        + extract(
            "template <typename T> static inline void pushWithLimit(std::deque<T> &queue, T &&msg)"
        )
        + "\n"
        + extract("void MessageStore::addLiveMessage(StoredMessage &&msg)")
        + "\n"
        + extract("void MessageStore::addLiveMessage(const StoredMessage &msg)")
        + "\n"
        + extract("bool MessageStore::containsM9Message(")
        + "\n"
        + extract("static inline bool readMessageRecord(")
        + "\n"
        + extract("static inline bool readM9LegacyMessageRecord(")
        + "\n"
        + extract("bool MessageStore::importM9Messages(")
        + "\n"
        + extract("template <typename Predicate> static bool eraseFirstMatch(")
        + "\n"
        + extract("template <typename Predicate> static size_t eraseAllM9(")
        + "\n"
        + extract("bool MessageStore::pruneHiddenMessages(")
        + "\n"
        + extract("void MessageStore::deleteOldestMessage(")
        + "\n"
        + extract("void MessageStore::deleteOldestMessageInChannel(")
        + "\n"
        + extract("void MessageStore::deleteOldestMessageWithPeer(")
        + "\n"
        + extract("void MessageStore::deleteAllMessagesInChannel(")
        + "\n"
        + extract("void MessageStore::deleteAllMessagesWithPeer(")
        + "\n"
        + extract("void MessageStore::deleteAllMessagesFromNode(")
        + "\n"
        + extract("void MessageStore::upgradeBootRelativeTimestamps(")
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
