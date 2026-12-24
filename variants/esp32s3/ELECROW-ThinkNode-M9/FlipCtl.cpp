#ifdef M9_SLINT
#include "FlipCtl.h"
#include "FlipCtlPaint.h"
#include "MeshWork.h"
#include "slint/Atlas.h"
#include "slint/Display.h"
#include "slint/Fleet.h"
#include "slint/ListFrame.h"
#include "slint/Scope.h"
#include "slint/Setup.h"
#include "slint/Symbols.h"
#include "slint/Tools.h"
#include "slint/WaypointGuide.h"
#include <cmath>
#include <cstdio>
#include <ctime>
#include <memory>

namespace flipctl
{
namespace
{
constexpr uint32_t NO_ID = UINT32_MAX;
constexpr unsigned CHANNELS = 8;
constexpr unsigned VISIBLE = 5;
enum class Page {
    Home,
    Nodes,
    Filters,
    Detail,
    Channels,
    Chats,
    Chat,
    Quick,
    QuickEdit,
    Map,
    Work,
    Settings,
    Tools,
    Reader,
    Atlas,
    Info,
    Pin,
    Roles,
    Setup,
    Find,
    Delete,
    Sensors,
    MapHome,
    Legend,
    NodeActions,
    NodeConfirm,
    NodeRequest,
    Ignored,
    Waypoints,
    WaypointPanel,
    PositionEdit
};
#ifdef M9_SIM_TEST
Page lastScreen{};
bool emuForceFrame = false;
unsigned lastIndex = 0, lastItems = 0;
unsigned visits[unsigned(Page::PositionEdit) + 1]{};
#endif
enum class Filter { All, Online, Direct, Location, Key };

const char *const ROLES[] = {"Client", "Client mute", "Tracker",       "Lost and found",
                             "Sensor", "TAK",         "Client hidden", "TAK tracker"};
const char *const FILTERS[] = {"All nodes", "Online", "Direct", "Has position", "Has public key"};
const char *const TOOLS[] = {"Mesh detector", "Signal scanner", "Trace route", "Neighbors", "Statistics", "Packet log"};
const char *const SETTINGS[] = {"Tools", "Brightness", "Screen timeout", "Message alert", "Device role", "Device info"};
const char *const MENU[] = {"MeshWork", "Chats", "Nodes", "Channels", "Map", "Settings"};
constexpr Icon ICONS[] = {icons::Tool, icons::Chat, icons::Network, icons::Channel, icons::Map, icons::Settings};
constexpr Icon TOOL_ICONS[] = {icons::Detector, icons::Scanner, icons::Network, icons::Node, icons::Statistics, icons::Log};
constexpr Icon SETTINGS_ICONS[] = {icons::Tool, icons::Screen, icons::Power, icons::Alert, icons::Role, icons::Info};
constexpr Icon FILTER_ICONS[] = {icons::Network, icons::Channel, icons::Node, icons::Map, icons::Key};
constexpr Action SETTINGS_ACTIONS[] = {Action::Settings, Action::Brightness, Action::Timeout,
                                       Action::Alert,    Action::Role,       Action::Settings};
constexpr Action TOOL_ACTIONS[] = {Action::Detector, Action::Scanner,    Action::Route,
                                   Action::Home,     Action::Statistics, Action::Packets};
constexpr Page SECTIONS[] = {Page::Work, Page::Chats, Page::Nodes, Page::Channels, Page::Map, Page::Settings};

template <typename... Args> std::string format(const char *pattern, Args... args)
{
    char buffer[96];
    std::snprintf(buffer, sizeof(buffer), pattern, args...);
    return buffer;
}

std::string value(const char *s, const char *fallback = "--")
{
    return s && *s ? s : fallback;
}

constexpr uint32_t onlineSeconds = 3660;

bool online(const NodeRecord &node, uint32_t now)
{
    return node.lastHeard && now >= node.lastHeard && now - node.lastHeard < onlineSeconds;
}

std::string distance(const NodeRecord *own, const NodeRecord &other, bool us = false)
{
    if (!own || !own->position.hasCoordinates() || !other.position.hasCoordinates())
        return "--";
    constexpr double RADIANS = 3.141592653589793 / 1800000000.0;
    const auto lat1 = own->position.latitude * RADIANS;
    const auto lat2 = other.position.latitude * RADIANS;
    const auto dLat = std::sin((lat2 - lat1) / 2);
    const auto dLon = std::sin((other.position.longitude * RADIANS - own->position.longitude * RADIANS) / 2);
    const double a = dLat * dLat + std::cos(lat1) * std::cos(lat2) * dLon * dLon;
    double km = 12742.0 * std::asin(std::sqrt(std::clamp(a, 0.0, 1.0)));
    if (us)
        return km < 0.1609344 ? format("%.0f ft", km * 3280.84) : format("%.1f mi", km / 1.609344);
    return km < 1 ? format("%.0f m", km * 1000) : format("%.1f km", km);
}

std::string shortName(const NodeRecord &node)
{
    return node.user.short_name[0] ? node.user.short_name : format("%04X", node.id & 0xffffU);
}

const char *delivery(const ChatHistory::Entry &entry)
{
    if (!entry.sent)
        return "";
    switch (entry.status) {
    case LogMessage::eHeard:
        return "Heard";
    case LogMessage::eAcked:
        return "ACK";
    case LogMessage::eNoResponse:
        return "No reply";
    case LogMessage::eFailed:
        return "Failed";
    case LogMessage::eNone:
        return "Pending";
    default:
        return "Sent";
    }
}

struct Cursor {
    Page page = Page::Home;
    unsigned index = 0;
};

class Screen
{
    Mesh &mesh;
    Language language() const { return mesh.uiLanguage(); }
    const char *tr(const char *label) const { return trStatic(language(), label); }
    std::string age(uint32_t now, uint32_t last) const
    {
        if (!now || !last || last > now)
            return tr("Unknown");
        uint32_t seconds = now - last;
        if (seconds < 60)
            return tr("Just now");
        if (seconds < 3600)
            return format(tr("%um ago"), seconds / 60);
        if (seconds < 86400)
            return format(tr("%uh ago"), seconds / 3600);
        return format(tr("%ud ago"), seconds / 86400);
    }

    std::string hops(int count) const
    {
        if (count < 0)
            return "--";
        if (!count)
            return tr("Direct");
        return format(count == 1 ? tr("%d hop") : tr("%d hops"), count);
    }

    bool ready = false, redacted = false, pairing = false, wakePrompt = false;
    Icon animation{};
    int iconX = 0, iconY = 0;
    uint32_t iconTick = 0;
    Action tool = Action::Settings;
    std::string pin;
    std::unique_ptr<Setup> setup;
    Cursor cursor;
    std::array<Cursor, 8> stack{};
    unsigned depth = 0;
    Criteria filters, editing;
    unsigned &filter = filters.flags;
    uint32_t deleteId = NO_ID;
    unsigned sensorPage = 0;
    bool fixedConfirm = false;
    DeviceOp confirmNodeOp = DeviceOp::Ignore;
    Editor positionEditor;
    std::array<std::string, 3> positionFields;
    bool positionConfirm = false;
    Editor search;
    bool enabled(Filter f) const { return filter & (1u << unsigned(f)); }
    uint32_t mapTime = 0;
    bool mapVisible(const NodeRecord &node) const { return !filters.active() || filters.accept(node, online(node, mapTime)); }
    bool commitFilter(const Criteria &next)
    {
        if (mesh.status().locked || !mesh.saveCriteria(next)) {
            notify("Not saved / check value");
            return false;
        }
        filters = next;
        sortedRevision = 0;
        return true;
    }
    bool fresh(const NodeRecord &n) const { return n.hopsAway == 0 && tools::freshSignal(n.signalValid, n.signalAt, ticks()); }
    std::string bannerText() const
    {
        if (!mesh.banner.visible(ticks()) || mesh.status().locked || cursor.page == Page::Setup || cursor.page == Page::Pin ||
            cursor.page == Page::Delete || cursor.page == Page::MapHome || cursor.page == Page::Work)
            return {};
        const auto &b = mesh.banner;
        const auto sender = b.sender && b.sender != b.chat ? " / " + name(b.sender) : std::string{};
        const char *kind = b.kind == Banner::Kind::Alert ? "ALERT" : b.kind == Banner::Kind::Detection ? "DETECTION" : "CHAT";
        return std::string(kind) + "  >  " + name(b.chat) + sender + "   " +
               (b.kind == Banner::Kind::Chat || b.text.empty() ? tr("New message") : b.text);
    }
    void applyFilters()
    {
        sortedRevision = 0;
        ids.clear();
        back();
        cursor.index = 0;
    }
    std::vector<uint32_t, NodeStoreAllocator<uint32_t>> ids;
    uint32_t selectedNode = 0;
    uint32_t recipient = NO_ID;
    uint32_t draftOwner = NO_ID;
    size_t messageOffset = 0;
    uint32_t historyTail = 0, lastUnread = 0, chatPulseAt = 0;
    size_t historySize = 0;
    bool russian = false, chatPulse = false;
    Editor replyEditor;
    unsigned replyIndex = 0;
    uint32_t lastUpdate = 0;
    uint32_t noticeStart = 0;
    const char *notice = nullptr;
    bool zoom = false;
    bool insertAfterOpen = false;
    bool neighbors = false;
    size_t readPage = 0;
    std::vector<std::string> pages;
    std::array<int, 36> signal{};
    unsigned samples = 0;
    uint32_t lastSample = 0;
    std::string savedDraft;
    uint32_t savedId = NO_ID;
    const NodeRecord *find(uint32_t id) const
    {
        const auto &nodes = mesh.nodes();
        const auto it = nodes.find(id);
        return it == nodes.end() ? nullptr : &it->second;
    }

    std::string name(uint32_t id) const
    {
        if (id < CHANNELS)
            return value(mesh.channelName(id), "Channel");
        const auto *node = find(id);
        return node ? shortName(*node) : format("!%08x", id);
    }

    void notify(const char *message)
    {
        noticeStart = ticks();
        notice = tr(message);
    }

    uint32_t sortedRevision = 0, sortedOwn = 0, sortedAt = 0, nextExpiry = 0;
    unsigned sortedFilter = 0;
    bool sortedNeighbors = false;

    void refreshNodes()
    {
        const auto state = mesh.status();
        const uint32_t revision = mesh.nodeRevision();
        const bool sameList = filter == sortedFilter && neighbors == sortedNeighbors && state.own == sortedOwn;
        if (revision && revision == sortedRevision && sameList &&
            (!enabled(Filter::Online) || (state.now >= sortedAt && state.now < nextExpiry)))
            return;
        sortedOwn = state.own;
        sortedAt = state.now;
        nextExpiry = UINT32_MAX;
        sortedRevision = revision;
        sortedFilter = filter;
        sortedNeighbors = neighbors;
        const uint32_t previous = sameList && cursor.index < ids.size() ? ids[cursor.index] : 0;
        ids.clear();
        for (const auto &item : mesh.nodes()) {
            const auto &node = item.second;
            if (node.id == state.own || !node.id)
                continue;
            if (enabled(Filter::Online) && node.lastHeard) {
                if (state.now < node.lastHeard)
                    nextExpiry = std::min(nextExpiry, node.lastHeard);
                else if (online(node, state.now))
                    nextExpiry = std::min(nextExpiry, node.lastHeard + onlineSeconds);
            }
            if (neighbors ? node.hopsAway != 0 : !filters.accept(node, online(node, state.now)))
                continue;
            ids.push_back(node.id);
        }
        std::sort(ids.begin(), ids.end(), [&](uint32_t a, uint32_t b) {
            const auto *left = find(a);
            const auto *right = find(b);
            if (left->favorite != right->favorite)
                return left->favorite;
            return left->lastHeard == right->lastHeard ? a < b : left->lastHeard > right->lastHeard;
        });
        auto pos = std::find(ids.begin(), ids.end(), previous);
        if (pos != ids.end())
            cursor.index = pos - ids.begin();
    }

    uint32_t channelAt(unsigned index) const
    {
        for (unsigned id = 0; id < CHANNELS; ++id)
            if (mesh.channelName(id) && index-- == 0)
                return id;
        return NO_ID;
    }

    unsigned count() const
    {
        unsigned n = 0;
        switch (cursor.page) {
        case Page::Find:
            return 6;
        case Page::MapHome:
            return 5;
        case Page::NodeActions:
            return 6;
        case Page::Ignored:
            return mesh.ignoredCount();
        case Page::Waypoints:
            return mesh.waypointCount();
        case Page::PositionEdit:
            return 4;
        case Page::Home:
            return std::size(MENU);
        case Page::Nodes:
            return ids.size();
        case Page::Filters:
            return std::size(FILTERS);
        case Page::Chats:
            return mesh.chatCount();
        case Page::Channels:
            for (unsigned id = 0; id < CHANNELS; ++id)
                n += mesh.channelName(id) != nullptr;
            return n;
        case Page::Quick:
            while (mesh.reply(n))
                ++n;
            return n + 1;
        case Page::Roles:
            return std::size(ROLES);
        case Page::Settings:
            return std::size(SETTINGS);
        case Page::Tools:
            return std::size(TOOLS);
        default:
            return 0;
        }
    }

    void refresh()
    {
        if (cursor.page == Page::Nodes)
            refreshNodes();
        if (cursor.page == Page::Detail) {
            const auto *node = find(selectedNode);
            if (!node || !fresh(*node))
                samples = 0;
            if (node && fresh(*node) &&
                (!samples || (node->signalSequence ? node->signalSequence : node->lastHeard) != lastSample)) {
                if (samples == signal.size()) {
                    std::move(signal.begin() + 1, signal.end(), signal.begin());
                    --samples;
                }
                signal[samples++] = node->rssi;
                lastSample = node->signalSequence ? node->signalSequence : node->lastHeard;
            }
        }
        unsigned n = count();
        cursor.index = n ? std::min(cursor.index, n - 1) : 0;
        lastUpdate = ticks();
    }

    void push(Page page, unsigned index = 0)
    {
        if (depth < stack.size())
            stack[depth++] = cursor;
        cursor = {page, index};
        if (page == Page::Map)
            zoom = false;
    }

    void home()
    {
        waypointForm.reset();
        waypointSelected = guiding = false;
        setup.reset();
        if (auto *active = mesh.activeTools())
            active->stop();
        meshwork::leave(mesh);
        if (mesh.panel() != Panel::Home)
            mesh.act(Action::Home);
        depth = 0;
        pages.clear();
        cursor = {};
        insertAfterOpen = false;
        neighbors = false;
        pin.clear();
    }

    void back()
    {
        if (cursor.page == Page::WaypointPanel)
            waypointForm.reset();
        if (cursor.page == Page::Setup)
            setup.reset();
        if (auto *active = mesh.activeTools())
            active->stop();
        if (cursor.page == Page::Chat || cursor.page == Page::Map)
            mesh.act(Action::Home);
        if (cursor.page == Page::Nodes)
            neighbors = false;
        if (cursor.page == Page::Reader)
            pages.clear();
        if (cursor.page == Page::Channels || cursor.page == Page::Chats)
            insertAfterOpen = false;
        cursor = depth ? stack[--depth] : Cursor{};
    }

    void selectChat(uint32_t id)
    {
        if (id == NO_ID || !mesh.act(Action::Chat, id)) {
            notify(mesh.status().restored ? "Chat unavailable" : "Restoring messages");
            return;
        }
        enterChat(id);
    }

    void enterChat(uint32_t id)
    {
        if (draftOwner != id) {
            const auto previous = draftOwner;
            auto oldText = std::move(mesh.editor.text);
            mesh.editor.set(savedId == id ? savedDraft : "");
            savedDraft = std::move(oldText);
            savedId = previous;
            draftOwner = id;
        }
        recipient = id;
        messageOffset = 0;
        historyTail = 0;
        historySize = 0;
        push(Page::Chat);
        if (insertAfterOpen) {
            insertAfterOpen = false;
            push(Page::Quick);
        }
    }

    void send()
    {
        if (mesh.editor.text.empty())
            return notify("Type a message first");
        if (mesh.editor.text.size() > mesh.messageLimit(recipient))
            return notify("Message too long");
        if (!mesh.status().tx)
            return notify("Radio TX disabled");
        if (mesh.panel() != Panel::Chat || mesh.chatId() != recipient ||
            (recipient < CHANNELS ? !mesh.channelName(recipient) : !find(recipient) || find(recipient)->unmessagable))
            return notify("Recipient unavailable");
        if (!mesh.send(recipient, mesh.editor.text))
            return notify(mesh.sendError());
        mesh.editor.set("");
        messageOffset = 0;
    }

    void readMessage()
    {
        const auto *history = mesh.history(recipient);
        if (!history || !history->size())
            return notify("No messages yet");
        const auto index = history->size() - 1 - std::min(messageOffset, history->size() - 1);
        std::string text = history->at(index).text.c_str();
        pages.clear();
        while (!text.empty()) {
            const size_t length = wrappedPrefix(text, 296, 164);
            if (!length)
                return;
            pages.push_back(text.substr(0, length));
            text.erase(0, length);
        }
        if (!pages.empty()) {
            readPage = 0;
            push(Page::Reader);
        }
    }

    void chatKey(uint32_t code)
    {
        const auto *history = mesh.history(recipient);
        if (code == Enter)
            return send();
        if (code == Up) {
            if (history && messageOffset + 1 < history->size())
                ++messageOffset;
        } else if (code == Down) {
            if (messageOffset)
                --messageOffset;
        } else if (code == Backspace)
            mesh.editor.erase();
        else if (code == Left)
            mesh.editor.left();
        else if (code == Right)
            mesh.editor.right();
        else if (code == Diacritic)
            russian = !russian;
        else if (code >= 32 && code < 127) {
            const auto glyph = typedKey(code, russian);
            if (mesh.editor.text.size() + glyph.size() > mesh.messageLimit(recipient) || !mesh.editor.insert(glyph))
                return notify("Message too long");
        }
    }

#include "slint/Instruments.inc"

    Fleet fleet;
    bool legendShown = false;
#include "slint/NavigationScreen.inc"
#include "slint/Navigator.inc"
#include "slint/Pages.inc"
#include "slint/Screen.inc"
#include "slint/WaypointScreen.inc"

    void openMap(uint32_t id = 0)
    {
        if (id && (!find(id) || !find(id)->position.hasCoordinates())) {
            selectedNode = id;
            if (cursor.page != Page::Detail && cursor.page != Page::Sensors) {
                sensorPage = 0;
                push(Page::Sensors);
            }
            return notify("No coordinates / U update");
        }
        waypointSelected = guiding = false;
        mapNode = id;
        if (mesh.act(Action::Map, id)) {
            if (!id || id == mesh.status().own)
                mesh.mapView().follow();
            push(Page::Map);
        } else
            notify("No map / check LittleFS or SD");
    }

    void mapKey(Key key)
    {
        if (key.code == 't' || key.code == 'T' || key.code == MAP_KEY)
            return enterAtlas(mapNode);
        switch (key.code) {
        case 'm':
        case 'M':
            waypointSelected = false;
            mapNode = 0;
            break;
        case 'n':
        case 'N':
            waypointSelected = false;
            mapNode = fleet.nextPeer(mapNode);
            if (!mapNode)
                notify("No peers in view");
            break;
        case 'c':
        case 'C':
            waypointSelected = waypointSelected && guiding;
            mapNode = 0;
            resumeFollow(mesh.mapView());
            break;
        default:
            moveMap(mesh.mapView(), zoom, key.code);
        }
    }

    void choose()
    {
        const auto i = cursor.index;
        if (cursor.page == Page::Detail)
            return selectChat(selectedNode);
        if (cursor.page == Page::Chats && !count())
            return push(Page::Channels);
        if (i >= count())
            return;
        switch (cursor.page) {
        case Page::Home:
            if (SECTIONS[i] == Page::Map)
                return openMap();
            if ((SECTIONS[i] == Page::Settings || SECTIONS[i] == Page::Work) && mesh.status().locked)
                return push(Page::Pin);
            if (SECTIONS[i] == Page::Work)
                meshwork::open(mesh);
            push(SECTIONS[i]);
            break;
        case Page::Nodes:
            if (!find(ids[i]))
                return notify("Node no longer available");
            if (selectedNode != ids[i])
                samples = 0;
            selectedNode = ids[i];
            push(Page::Detail);
            break;
        case Page::Filters: {
            Criteria next;
            next.flags = i ? 1u << i : 0;
            if (commitFilter(next))
                applyFilters();
            return;
        }
        case Page::Channels:
            selectChat(channelAt(i));
            break;
        case Page::Chats:
            selectChat(mesh.chatAt(i));
            break;
        case Page::Quick: {
            const auto *reply = mesh.reply(i);
            if (!reply) {
                replyIndex = i;
                replyEditor.set("");
                return push(Page::QuickEdit);
            }
            if (mesh.editor.text.size() + strlen(reply) > mesh.messageLimit(recipient) || !mesh.editor.insert(reply))
                return notify("Reply does not fit");
            back();
            break;
        }
        case Page::Roles:
            if (mesh.act(Action::Role, i))
                back();
            else
                notify("Role unavailable");
            break;
        case Page::Settings:
            if (i == 4 && !mesh.status().locked)
                push(Page::Roles);
            else if (i == 0 && !mesh.status().locked)
                push(Page::Tools);
            else
                native(SETTINGS_ACTIONS[i]);
            break;
        case Page::Tools:
            if (i == 2) {
                push(Page::Nodes);
                notify("Choose peer, then Right for route");
            } else if (i == 3) {
                neighbors = true;
                sortedRevision = 0;
                ids.clear();
                push(Page::Nodes);
            } else {
                native(TOOL_ACTIONS[i]);
            }
            break;
        default:
            break;
        }
    }

    void native(Action action, uint32_t id = 0)
    {
        if (mesh.status().locked)
            return notify("Settings locked");
        if (!mesh.act(action, id))
            return notify("Option unavailable");
        if (action >= Action::Settings && action <= Action::Packets) {
            tool = action;
            toolPage = 0;
            routeReport = packetDetail = false;
            packetCursor = 0;
            toolPages = 1;
            trace = {};
            tracing = false;
            push(Page::Info);
        }
    }

    void handle(Key key)
    {
        notice = nullptr;
        const auto code = key.code;
        const Page page = cursor.page;
        if (code == HOME_KEY)
            return home();
        if (page == Page::Find)
            return editFind(key);
        if (page == Page::MapHome)
            return mapHomeKey(key);
        if (waypointKey(key))
            return;
        if (navigationKey(key))
            return;
        if (code == CHAT_KEY && !bannerText().empty()) {
            const auto target = mesh.banner.chat;
            mesh.banner.clear();
            home();
            return selectChat(target);
        }
        if ((page == Page::Home || page == Page::Nodes || page == Page::Map || page == Page::Atlas) &&
            (code == 'i' || code == 'I')) {
            selectedNode = mesh.status().own;
            sensorPage = 0;
            return push(Page::Sensors);
        }
        if ((page == Page::Map || page == Page::Atlas) && (code == 'h' || code == 'H')) {
            fixedConfirm = false;
            return push(Page::MapHome);
        }
        if ((page == Page::Map || page == Page::Atlas) && (code == 'w' || code == 'W'))
            return push(Page::Waypoints);
        if (page == Page::Nodes && (code == 'b' || code == 'B'))
            return push(Page::Ignored);
        if ((page == Page::Detail || page == Page::Sensors) && selectedNode != mesh.status().own && (code == 'u' || code == 'U'))
            return push(Page::NodeActions);
        if (page == Page::Delete) {
            if (code == Escape || code == Left)
                return back();
            if (code == Enter && key.held) {
                const bool ok = !mesh.status().locked && mesh.perform(DeviceOp::DeleteChat, deleteId);
                back();
                notify(ok ? "Chat deleted" : "Delete failed");
            }
            return;
        }
        if (page == Page::Chats && code == Backspace && cursor.index < count()) {
            if (mesh.status().locked)
                return notify("Settings locked");
            deleteId = mesh.chatAt(cursor.index);
            return push(Page::Delete);
        }
        if ((page == Page::Nodes || page == Page::Filters) && !neighbors && (code == 'n' || code == 'N' || code == '/')) {
            editing = filters;
            search.set(editing.name);
            if (page == Page::Filters)
                back();
            return push(Page::Find);
        }
        if (page == Page::Filters && (code == ' ' || code == Right)) {
            auto next = filters;
            if (!cursor.index)
                next = {};
            else {
                next.flags ^= 1u << cursor.index;
                if (next.flags & Criteria::direct)
                    next.hops = 0;
            }
            commitFilter(next);
            return;
        }
        if (page == Page::Detail && (code == Down || code == Up)) {
            sensorPage = 0;
            return push(Page::Sensors);
        }
        if (page == Page::Sensors && (code == Up || code == Down)) {
            sensorPage ^= 1;
            return;
        }
        if (page == Page::Sensors && code == Enter)
            return back();
        if (page == Page::Quick && code == Enter && key.held) {
            if (!mesh.reply(cursor.index))
                return;
            choose();
            if (cursor.page == Page::Chat)
                send();
            return;
        }
        if (page == Page::Quick && code == Right) {
            if (mesh.status().locked)
                return notify("Settings locked");
            replyIndex = cursor.index;
            replyEditor.set(mesh.reply(replyIndex) ? mesh.reply(replyIndex) : "");
            return push(Page::QuickEdit);
        }
        if (page == Page::QuickEdit) {
            if (code == Escape)
                return back();
            if (code == Enter) {
                if (!mesh.saveReply(replyIndex, replyEditor.text))
                    return notify("Not saved / check value");
                back();
                return notify("Reply saved");
            }
            if (code == Backspace)
                replyEditor.erase();
            else if (code == Left)
                replyEditor.left();
            else if (code == Right)
                replyEditor.right();
            else if (code == Diacritic)
                russian = !russian;
            else if (code >= 32 && code < 127 && !replyEditor.insert(typedKey(code, russian)))
                notify("Reply does not fit");
            return;
        }
        if (selectedNode != mesh.status().own && (page == Page::Detail || page == Page::Sensors) &&
            (code == 'f' || code == 'F')) {
            if (mesh.status().locked || !mesh.perform(DeviceOp::Favorite, selectedNode))
                notify("Favorite unavailable");
            return;
        }
        if (page == Page::Setup) {
            if (mesh.status().locked || !setup || !setup->key(key))
                back();
            return;
        }
        if (page == Page::Legend) {
            if (code == 'h' || code == 'H' || code == 'i' || code == 'I') {
                back();
                handle(key);
                return;
            }
            if (code == Escape || code == Enter || code == 'l' || code == 'L')
                back();
            return;
        }
        if ((page == Page::Atlas || page == Page::Map) && (code == 'l' || code == 'L'))
            return push(Page::Legend);
        if (page == Page::Pin) {
            if (code == Escape) {
                pin.clear();
                back();
            } else if (code == Backspace && !pin.empty()) {
                pin.pop_back();
            } else if (code >= '0' && code <= '9' && pin.size() < 6) {
                pin += char(code);
            } else if (code == Enter) {
                const bool unlocked = mesh.unlock(pin);
                pin.clear();
                back();
                if (unlocked)
                    choose();
                else
                    notify("Settings locked");
            }
            return;
        }
        if (code == PING_KEY || code == GPS_KEY) {
            if (mesh.status().locked || !mesh.act(code == PING_KEY ? Action::Ping : Action::GPS))
                return notify("Option unavailable");
            return notify(code == PING_KEY ? "Ping sent" : "GPS toggled");
        }
        if (instrument() && instrumentInput(key))
            return;
        if (page == Page::Info && code == Enter)
            return back();
        if (instrument() && (code == Up || code == Down)) {
            toolPage = (toolPage + (code == Up ? toolPages - 1 : 1)) % toolPages;
            return;
        }
        if (page == Page::Home && code == Enter && key.held)
            return enterAtlas(0);
        if (page == Page::Work && code != MAP_KEY && code != CHAT_KEY && code != REPLY_KEY) {
            if (mesh.status().locked || !meshwork::key(mesh, code))
                back();
            return;
        }
        if (code == Escape)
            return back();
        if (code == CHAT_KEY) {
            home();
            return push(Page::Chats);
        }
        if (code == REPLY_KEY) {
            if (page == Page::Chat)
                return push(Page::Quick);
            if (page == Page::Quick)
                return back();
            home();
            insertAfterOpen = true;
            return push(mesh.chatCount() ? Page::Chats : Page::Channels);
        }
        if (page == Page::Atlas)
            return atlasKey(key);
        if (page == Page::Home && (code == 'r' || code == 'R')) {
            const auto state = mesh.status();
            if (state.locked)
                return notify("Settings locked");
            setup.reset(new (std::nothrow) Setup(mesh));
            if (!setup)
                return notify("Not enough memory");
            setup->radioSetup(regionMissing(state));
            return push(Page::Setup);
        }
        if (page == Page::Home && (code == 'm' || code == 'M'))
            return enterAtlas(0);
        if (page == Page::Map)
            return mapKey(key);
        if (code == MAP_KEY) {
            if (page == Page::Detail || page == Page::Sensors)
                return openMap(selectedNode);
            if (page == Page::Nodes && cursor.index < ids.size())
                return openMap(ids[cursor.index]);
            home();
            return openMap();
        }
        if (page == Page::Chat) {
            if (key.held && code == Backspace) {
                const auto *history = mesh.history(recipient);
                if (!history || !history->size())
                    return notify("No messages yet");
                const auto &entry = history->at(history->size() - 1 - std::min(messageOffset, history->size() - 1));
                if (!entry.sent || (entry.status != LogMessage::eFailed && entry.status != LogMessage::eNoResponse))
                    return notify("No failed message selected");
                if (!mesh.editor.text.empty())
                    return notify("Clear draft before retry");
                mesh.editor.set(entry.text);
                return notify("Retry ready / press Send");
            }
            if (code == Enter && mesh.editor.cursor && mesh.editor.text[mesh.editor.cursor - 1] == ' ') {
                mesh.editor.text[mesh.editor.cursor - 1] = '\n';
                return;
            }
            if (key.held && code == Enter)
                return readMessage();
            return chatKey(code);
        }
        if (page == Page::Reader) {
            if (code == Enter)
                return back();
            if ((code == Up || code == Left) && readPage)
                --readPage;
            if ((code == Down || code == Right) && readPage + 1 < pages.size())
                ++readPage;
            return;
        }
        if (code == Left)
            return back();
        if (code == Right) {
            if (page == Page::Settings || page == Page::Channels) {
                if (mesh.status().locked)
                    return notify("Settings locked");
                setup.reset(new (std::nothrow) Setup(mesh));
                if (!setup)
                    return notify("Not enough memory");
                if (page == Page::Channels && cursor.index < count())
                    setup->channel(channelAt(cursor.index));
                return push(Page::Setup);
            }
            if (page == Page::Nodes && !neighbors)
                return push(Page::Filters, filter ? __builtin_ctz(filter) : 0);
            if (page == Page::Detail)
                return native(Action::Route, selectedNode);
            if (page == Page::Chats)
                return push(Page::Channels);
        }
        if (code == Enter || code == Right)
            return choose();
        unsigned n = count();
        if (n && code == Up)
            cursor.index = (cursor.index + n - 1) % n;
        if (n && code == Down)
            cursor.index = (cursor.index + 1) % n;
    }

    template <class Painter> void list(Painter &p, const Status &s);
    static constexpr const char *METRICS[] = {"Distance", "Route", "RSSI", "SNR", "Battery", "Channel"};
    std::array<std::string, 6> metrics(const Status &s, const NodeRecord &node) const;
    void message(const ChatHistory::Entry &entry, std::string &meta, std::string &body) const;
    static std::string draftLine(std::string draft, unsigned pos);

  public:
    explicit Screen(Mesh &source) : mesh(source), filters(source.criteria()), lastUnread(source.status().unread) {}

#ifdef M9_SIM_TEST
    void testMessage(const ChatHistory::Entry &entry, std::string &meta, std::string &body) const { message(entry, meta, body); }
#endif

    const Raster *tick(Key key, bool force)
    {
        display.inverted = mesh.inverted();
        const bool locked = mesh.redacted();
        if (!locked && mesh.screenLocked()) {
            if (!wakePrompt) {
                home();
                wakePrompt = true;
                notice = nullptr;
                force = true;
            }
            if (mesh.pinPaused())
                pin.clear();
            else if (key.code >= '0' && key.code <= '9' && pin.size() < 6)
                pin += char(key.code);
            else if (key.code == Backspace && !pin.empty())
                pin.pop_back();
            else if (key.code == Escape)
                pin.clear();
            else if (key.code == Enter) {
                const bool ok = mesh.unlockScreen(pin);
                pin.clear();
                if (!ok)
                    notify("Incorrect PIN");
            }
            if (mesh.screenLocked()) {
                if (!force && ready && !key.code && elapsed(lastUpdate) < 1000)
                    return nullptr;
                slint::Frame f{};
                slint::ListFrame ui(f, rowIcons, listStorage, language());
                f.mode = slint::Work;
                ui.title(tr("Screen locked"), "ThinkNode M9");
                ui.text(10, 58, 300, tr("Enter your PIN"), 20, INK, Align::Center);
                for (unsigned i = 0; i < 6; ++i) {
                    const int x = 33 + i * 43;
                    ui.box(x, 100, 36, 44, INK, 5, i < pin.size() ? 0 : 2);
                    if (i < pin.size())
                        ui.box(x + 14, 118, 8, 8, AMBER, 4);
                }
                ui.text(8, 164, 304,
                        mesh.pinPaused() ? tr("Try again in 30 seconds")
                                         : (notice && elapsed(noticeStart) < 1800 ? notice : tr("Use the number keys")),
                        14, INK, Align::Center);
                ui.footer("Clear", "", "Delete", "Unlock");
                ui.finish();
                ready = display.render(f);
                lastUpdate = ticks();
                return ready ? display.data() : nullptr;
            }
        }
        if (wakePrompt) {
            wakePrompt = false;
            pin.clear();
            notice = nullptr;
            key = {};
            force = true;
        }
        const bool pair = !locked && mesh.pairing();
        if (pair || locked || mesh.screenLocked()) {
            mesh.waypointNotice = {};
            if (auto *active = mesh.activeTools())
                active->stop();
        }
        if (pair != pairing) {
            if (pair && (cursor.page == Page::Setup || cursor.page == Page::WaypointPanel))
                home();
            pairing = pair;
            force = true;
        }
        if (pair) {
            if (!force && ready && elapsed(lastUpdate) < 1000)
                return nullptr;
            slint::Frame f{};
            f.mode = slint::Reader;
            f.heading = "> Bluetooth";
            const auto code = mesh.pairingCode();
            f.name = code.c_str();
            ready = display.render(f);
            lastUpdate = ticks();
            return ready ? display.data() : nullptr;
        }
        if (locked != redacted) {
            redacted = locked;
            home();
            notice = nullptr;
            force = true;
        }
        if (redacted) {
            if (!force && ready)
                return nullptr;
            slint::Frame f{};
            f.mode = slint::Reader;
            f.heading = "> ThinkNode M9";
            f.name = tr("Locked");
            ready = display.render(f);
            return ready ? display.data() : nullptr;
        }
        if ((cursor.page == Page::Work || cursor.page == Page::Setup || cursor.page == Page::WaypointPanel) &&
            mesh.status().locked) {
            home();
            key = {};
            force = true;
        }
        if (cursor.page == Page::Home && mesh.inviteStatus().state == invite::State::Incoming && !mesh.status().locked) {
            setup.reset(new (std::nothrow) Setup(mesh));
            if (setup && setup->incoming()) {
                push(Page::Setup);
                key = {};
                force = true;
            }
        }
        if (setup && (setup->expireQr(ticks()) || setup->scanDue(ticks())))
            force = true;
        if (mesh.banner.chat != NO_ID && (!mesh.banner.visible(ticks()) || redacted || mesh.screenLocked() || pairing)) {
            mesh.banner.clear();
            force = true;
        }
        if (mesh.waypointNotice.id && (elapsed(mesh.waypointNotice.at) >= 8000 || mesh.status().locked)) {
            mesh.waypointNotice = {};
            force = true;
        }
        if (key.code) {
            handle(key);
            force = true;
        }
        if (cursor.page == Page::Work)
            meshwork::poll(mesh);
        mesh.chatVisibility(recipient, cursor.page == Page::Chat && messageOffset == 0);
        const auto unreadNow = mesh.status().unread;
        if (unreadNow > lastUnread) {
            chatPulse = true;
            chatPulseAt = ticks();
        }
        lastUnread = unreadNow;
        if (chatPulse && elapsed(chatPulseAt) >= 3000) {
            chatPulse = false;
            if (cursor.page == Page::Chats)
                force = true;
        }
        if (key.code)
            display.inverted = mesh.inverted();
        force |= advanceInstruments();
        force |= refreshWaypointNotice();
        if (waypointSelected && (!ready || force || elapsed(lastUpdate) >= 1000))
            checkSelectedWaypoint();
        if (notice && elapsed(noticeStart) >= 1800) {
            notice = nullptr;
            force = true;
        }
        if (!force && ready && (cursor.page == Page::Chats || elapsed(lastUpdate) < 1000)) {
            if (instrument() && ((tool == Action::Detector && mesh.activeTools() &&
                                  mesh.activeTools()->mode() == tools::ActiveTools::Mode::Detector) ||
                                 (tool == Action::Route && tracing))) {
                if (elapsed(instrumentTick) < 200)
                    return nullptr;
                display.data()->begin();
                paintInstrument(*display.data());
                return display.data();
            }
            if (cursor.page == Page::NodeRequest && mesh.nodeRequest.state(ticks()) == RequestState::Waiting &&
                elapsed(requestPainted) >= 200) {
                display.data()->begin();
                paintRequest();
                return display.data();
            }
            if (cursor.page == Page::Setup && setup && setup->animateProfile(ticks())) {
                display.data()->begin();
                setup->paintOverlay(*display.data());
                return display.data();
            }
            if (animation.empty() || elapsed(iconTick) < 200)
                return nullptr;
            iconTick = ticks();
            display.data()->begin();
            display.icon(animation[(iconTick / 200) % animation.size()], iconX, iconY, true, true);
            return display.data();
        }
        refresh();
        if (cursor.page == Page::Map || cursor.page == Page::Atlas)
            mapTime = mesh.status().now;
        bool mapChanged = false;
        if (cursor.page == Page::Map) {
            if (!display.prepare(slint::Chart))
                return nullptr;
            auto &view = mesh.mapView();
            trackSelf(view, mesh.status());
            const bool moved = view.takeChange();
            mapChanged = mesh.drawMap(*display.data()->map, moved || legendShown || !display.wasChart(), display.roadIndex());
        }
        ready = renderPage();
        if (!ready)
            return nullptr;
#ifdef M9_SIM_TEST
        lastScreen = cursor.page;
        lastIndex = cursor.index;
        lastItems = count();
        if (unsigned(lastScreen) < std::size(visits))
            ++visits[unsigned(lastScreen)];
#endif
        if (cursor.page == Page::Legend) {
            if (!legendShown || force) {
                carto::key(*display.data()->map);
                display.data()->mapChanged();
            }
            legendShown = true;
            return display.data();
        }
        if (mapChanged)
            display.chartChanged(legendShown);
        legendShown = false;
        if (cursor.page == Page::Map || cursor.page == Page::Atlas) {
            const bool offline = cursor.page == Page::Atlas;
            const auto &camera = offline ? atlas.view : mesh.mapView();
            fleet.update(
                *display.data(), camera, mesh.nodes(), mesh.status().own, offline ? atlas.target : mapNode, ticks(), offline,
                [&](const auto &node) { return mapVisible(node); }, waypointSelected ? &waypointPoint : nullptr, camera.panned(),
                waypointSelected && guiding);
        }

        if (cursor.page == Page::NodeRequest)
            paintRequest();
        if (cursor.page == Page::WaypointPanel && waypointForm)
            paintWaypointPanel();
        if (setup && cursor.page == Page::Setup)
            setup->paintOverlay(*display.data());
        if (instrument())
            paintInstrument(*display.data());
        const bool dashboard = cursor.page == Page::Home;
        const int pitch = dashboard ? 24 : rowHeight;
        animation = {};
        for (unsigned i = 0; i < rowIcons.size(); ++i) {
            const auto strip = dashboard ? ICONS[i] : rowIcons[i];
            if (strip.empty())
                continue;
            const bool selected = dashboard ? i == cursor.index : int(i) == activeRow;
            const auto &mask = strip[selected ? (ticks() / 200) % strip.size() : 0];
            const int x = 11 + (14 - int(mask.width)) / 2;
            const int y = (dashboard ? 71 : rowTop) + int(i) * pitch + (pitch - int(mask.height)) / 2;
            const bool animate = cursor.page != Page::Chats || (chatPulse && mesh.chatUnread(mesh.chatAt(cursor.index)));
            if (selected && strip.size() > 1 && animate) {
                animation = strip;
                iconX = x;
                iconY = y;
                iconTick = ticks();
            }
            display.icon(mask, x, y, selected, selected && strip.size() > 1);
        }
        return display.data();
    }
};

template <class Painter> void Screen::list(Painter &p, const Status &s)
{
    const auto page = cursor.page;
    const unsigned n = count();
    std::string title, extra = n ? format("%u / %u", cursor.index + 1, n) : "0";
    switch (page) {
    case Page::Nodes:
        title = neighbors ? tr("Neighbors / Direct")
                          : std::string(tr("Nodes")) + " / " +
                                (!filters.name.empty()   ? filters.name
                                 : filters.hops          ? tr("Combined")
                                 : filter & (filter - 1) ? tr("Combined")
                                                         : tr(FILTERS[filter ? __builtin_ctz(filter) : 0]));
        break;
    case Page::Filters:
        title = tr("Node filter");
        break;
    case Page::Channels:
        title = tr("Channels");
        break;
    case Page::Chats:
        title = tr("Chats");
        extra = format(tr("%u new"), s.unread);
        break;
    case Page::Quick:
        title = tr("Quick replies");
        extra = name(recipient);
        break;
    case Page::Roles:
        title = tr("Role / reboot");
        break;
    case Page::Settings:
        title = tr("Settings");
        break;
    case Page::Tools:
        title = tr("Tools");
        break;
    default:
        return;
    }
    if (insertAfterOpen)
        title = tr("Choose a chat");
    p.title(title, extra);
    if (page == Page::Nodes)
        p.frame.gridX = neighbors ? 2 : 1;
    if (page == Page::Tools)
        p.frame.gridX = 3;
    if (!n) {
        const char *empty = page == Page::Nodes      ? "No matching nodes"
                            : page == Page::Channels ? "No active channels"
                            : page == Page::Quick    ? "No replies configured"
                                                     : "No messages yet";
        p.empty(tr(empty), tr(page == Page::Chats                 ? "Press Enter to choose a channel"
                              : page == Page::Nodes && !neighbors ? "Right opens the node filter"
                                                                  : "Back to return"));
    }
    const unsigned visible = page == Page::Settings || page == Page::Tools ? 6 : VISIBLE;
    const unsigned first = cursor.index < visible ? 0 : cursor.index - visible + 1;
    const int height = 180 / visible;
    for (unsigned i = first; i < std::min(n, first + visible); ++i) {
        const int y = 37 + (i - first) * height;
        const bool selected = i == cursor.index;
        switch (page) {
        case Page::Nodes: {
            const auto *node = find(ids[i]);
            if (node) {
                p.frame.signal[p.frame.samples++] = fresh(*node) ? (node->rssi ? node->rssi : 1) : 0;
                p.row(y, height, selected, (node->favorite || filters.highlighted(*node)) ? Icon{icons::Star} : Icon{icons::Node},
                      shortName(*node) + "   " + node->user.long_name, fresh(*node) ? format("%d dBm", node->rssi) : "",
                      distance(find(s.own), *node, mesh.imperial()) + "  /  " + hops(node->hopsAway) + "  /  " +
                          age(s.now, node->lastHeard));
            }
            break;
        }
        case Page::Filters:
            p.row(y, height, selected, (i ? filter & (1u << i) : !filter) ? Icon{icons::Check} : FILTER_ICONS[i], tr(FILTERS[i]),
                  (i ? filter & (1u << i) : !filter) ? "On" : "");
            break;
        case Page::Chats:
        case Page::Channels: {
            const uint32_t id = page == Page::Chats ? mesh.chatAt(i) : channelAt(i);
            if (page == Page::Channels) {
                const auto key = mesh.channelKey(id);
                const Icon icon = key == ChannelKey::None      ? icons::OpenLock
                                  : key == ChannelKey::Default ? icons::Key
                                  : key == ChannelKey::Custom  ? icons::Lock
                                                               : icons::Channel;
                const char *label = key == ChannelKey::None      ? "No key"
                                    : key == ChannelKey::Default ? "Default key"
                                    : key == ChannelKey::Custom  ? "Custom key"
                                                                 : "Key unknown";
                p.row(y, height, selected, icon, name(id), format("CH %u", id), tr(label));
                break;
            }
            const auto snippet = mesh.preview(id);
            std::string last = snippet.empty() ? tr("No messages") : std::string(snippet);
            const Icon icon = mesh.chatUnread(id) && chatPulse ? Icon{icons::UnreadChat}
                              : id < CHANNELS                  ? Icon{icons::Channel}
                                                               : Icon{icons::Chat};
            p.row(y, height, selected, icon, name(id),
                  mesh.chatUnread(id) ? format(tr("%u new"), mesh.chatUnread(id))
                  : id < CHANNELS     ? format("CH %u", id)
                                      : "Direct",
                  last);
            break;
        }
        case Page::Quick:
            p.row(y, height, selected, icons::Chat, mesh.reply(i) ? mesh.reply(i) : tr("+ Add reply"));
            break;
        case Page::Roles:
            p.row(y, height, selected, icons::Role, tr(ROLES[i]));
            break;
        case Page::Settings: {
            std::string current;
            switch (i) {
            case 0:
                current = "6";
                break;
            case 1:
                current = format("%d%%", s.brightness);
                break;
            case 2:
                current = s.timeout ? format("%d s", s.timeout) : tr("Off");
                break;
            case 3:
                current = tr(s.alerts ? "On" : "Off");
                break;
            case 4:
                current = value(s.role);
                break;
            case 5:
                current = "M9";
                break;
            }
            p.row(y, height, selected, SETTINGS_ICONS[i], tr(SETTINGS[i]), current);
            break;
        }
        case Page::Tools: {
            constexpr const char *hints[] = {"Direct radio links", "RSSI history by peer", "Follow a packet",
                                             "One-hop nodes",      "Timing and memory",    "Last 200 packets"};
            p.row(y, height, selected, TOOL_ICONS[i], tr(TOOLS[i]), {}, tr(hints[i]));
            break;
        }
        default:
            break;
        }
    }
    if (page == Page::Nodes)
        p.footer("Back", neighbors ? "Up" : "> Filter", neighbors ? "Down" : "B Ignored", "Details");
    else if (page == Page::Filters)
        p.footer("Apply", "Up / Dn", "> Toggle", "Only");
    else if (page == Page::Settings)
        p.footer("Back", "Up / Dn", "> Setup", "Select");
    else if (page == Page::Channels)
        p.footer("Back", "Up / Dn", "> Edit", "Select");
    else if (page == Page::Chats)
        p.footer("Back", "> Channel", "Del chat", n ? "Open" : "Channels");
    else if (page == Page::Quick)
        p.footer("Back", "Up / Dn", "> Edit", "Insert");
    else
        p.footer("Back", "Up", "Down", "Select");
}

std::array<std::string, 6> Screen::metrics(const Status &s, const NodeRecord &node) const
{
    const auto battery = node.deviceMetrics.battery_level;
    return {distance(find(s.own), node, mesh.imperial()),
            hops(node.hopsAway),
            fresh(node) ? format("%d dBm", node.rssi) : "--",
            fresh(node) ? format("%.1f dB", node.snr) : "--",
            node.hasDeviceMetrics ? battery > 100 ? tr("External") : format("%u%%", battery) : "--",
            name(node.channel)};
}

void Screen::message(const ChatHistory::Entry &entry, std::string &meta, std::string &body) const
{
    body = entry.text.c_str();
    meta = entry.sent ? std::string(tr("Me")) + "  " + tr(delivery(entry)) : name(entry.node);
    if (entry.timestamp) {
        const time_t stamp = entry.timestamp;
        std::tm local{};
        if (localtime_r(&stamp, &local))
            meta = format("%02d:%02d  ", local.tm_hour, local.tm_min) + meta;
    }
}

std::string Screen::draftLine(std::string draft, unsigned pos)
{
    std::replace(draft.begin(), draft.end(), '\f', ' ');
    const auto at = std::min<size_t>(pos, draft.size());
    const auto prefix = draft.substr(0, at);
    int width = measure(prefix);
    size_t start = 0;
    while (width > 200 && start < at) {
        width -= flipctl::advance(prefix, start);
        start = nextChar(prefix, start);
    }
    return prefix.substr(start) + "|" + draft.substr(at);
}
} // namespace

const Raster *update(Mesh &mesh, Key key, bool force)
{
    static Screen screen(mesh);
    return screen.tick(key, force);
}
} // namespace flipctl
#endif
