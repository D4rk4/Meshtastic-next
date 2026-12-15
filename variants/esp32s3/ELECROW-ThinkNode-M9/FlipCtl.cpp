#ifdef M9_SLINT
#include "FlipCtl.h"
#include "FlipCtlPaint.h"
#include "MeshWork.h"
#include "slint/Atlas.h"
#include "slint/Display.h"
#include "slint/Fleet.h"
#include "slint/Symbols.h"
#include "slint/ListFrame.h"
#include <cmath>
#include <cstdio>
#include <ctime>

namespace flipctl
{
namespace
{
constexpr uint32_t NO_ID = UINT32_MAX;
constexpr unsigned CHANNELS = 8;
constexpr unsigned VISIBLE = 5;
enum class Page { Home, Nodes, Filters, Detail, Channels, Chats, Chat, Quick, Map, Work, Settings, Tools, Reader, Atlas, Info, Pin, Roles, Legend };
enum class Filter { All, Online, Direct, Location, Key };

const char *const ROLES[] = {"Client", "Client mute", "Tracker", "Lost and found"};
const char *const FILTERS[] = {"All nodes", "Online", "Direct", "Has position", "Has public key"};
const char *const TOOLS[] = {"Mesh detector", "Signal scanner", "Trace route", "Neighbors", "Statistics", "Packet log"};
const char *const SETTINGS[] = {"Tools", "Brightness", "Screen timeout", "Message alert", "Device role", "Device info"};
const char *const MENU[] = {"MeshWork", "Chats", "Nodes", "Channels", "Map", "Settings"};
constexpr Icon ICONS[] = {icons::Tool, icons::Chat, icons::Network, icons::Channel, icons::Map, icons::Settings};
constexpr Icon TOOL_ICONS[] = {icons::Detector, icons::Scanner, icons::Network, icons::Node, icons::Statistics, icons::Log};
constexpr Icon SETTINGS_ICONS[] = {icons::Tool, icons::Screen, icons::Power, icons::Alert, icons::Role, icons::Settings};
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

std::string age(uint32_t now, uint32_t last)
{
    if (!now || !last || last > now)
        return "Unknown";
    uint32_t seconds = now - last;
    if (seconds < 60)
        return "Just now";
    if (seconds < 3600)
        return format("%um ago", seconds / 60);
    if (seconds < 86400)
        return format("%uh ago", seconds / 3600);
    return format("%ud ago", seconds / 86400);
}

bool online(const NodeRecord &node, uint32_t now)
{
    return node.lastHeard && now >= node.lastHeard && now - node.lastHeard < 3660;
}

std::string hops(int count)
{
    if (count < 0)
        return "--";
    if (!count)
        return "Direct";
    return format(count == 1 ? "%d hop" : "%d hops", count);
}

std::string distance(const NodeRecord *own, const NodeRecord &other)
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
    bool ready = false, redacted = false, pairing = false;
    Icon animation{};
    int iconX = 0, iconY = 0;
    uint32_t iconTick = 0;
    Action tool = Action::Settings;
    std::string pin;
    Cursor cursor;
    std::array<Cursor, 8> stack{};
    unsigned depth = 0;
    Filter filter = Filter::All;
    std::vector<uint32_t, NodeStoreAllocator<uint32_t>> ids;
    uint32_t selectedNode = 0;
    uint32_t recipient = NO_ID;
    uint32_t draftOwner = NO_ID;
    size_t messageOffset = 0;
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
        notice = message;
    }

    void refreshNodes()
    {
        const auto state = mesh.status();
        const uint32_t previous = cursor.index < ids.size() ? ids[cursor.index] : 0;
        ids.clear();
        for (const auto &item : mesh.nodes()) {
            const auto &node = item.second;
            if (node.id == state.own || !node.id)
                continue;
            if ((neighbors && node.hopsAway != 0) ||
                (!neighbors &&
                 ((filter == Filter::Online && !online(node, state.now)) || (filter == Filter::Direct && node.hopsAway != 0) ||
                  (filter == Filter::Location && !node.position.hasCoordinates()) ||
                  (filter == Filter::Key && (!node.hasKey || node.hasBadKey)))))
                continue;
            ids.push_back(node.id);
        }
        std::sort(ids.begin(), ids.end(), [&](uint32_t a, uint32_t b) {
            const auto *left = find(a);
            const auto *right = find(b);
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
            return n;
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
            if (node && node->rssi && (!samples || node->lastHeard != lastSample)) {
                if (samples == signal.size()) {
                    std::move(signal.begin() + 1, signal.end(), signal.begin());
                    --samples;
                }
                signal[samples++] = node->rssi;
                lastSample = node->lastHeard;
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
        meshwork::closeDemo();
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
        if (mesh.editor.text.size() > Editor::limit)
            return notify("Message too long");
        if (!mesh.status().tx)
            return notify("Radio TX disabled");
        if (mesh.panel() != Panel::Chat || mesh.chatId() != recipient ||
            (recipient < CHANNELS ? !mesh.channelName(recipient) : !find(recipient) || find(recipient)->unmessagable))
            return notify("Recipient unavailable");
        if (!mesh.send(recipient, mesh.editor.text))
            return notify("Send failed");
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
            mesh.editor.rotate();
        else if (code >= 32 && code < 127) {
            if (!mesh.editor.insert(std::string(1, char(code))))
                return notify("Message too long");
        }
    }

    Fleet fleet;
    bool legendShown = false;
#include "slint/Screen.inc"
#include "slint/Pages.inc"

    void openMap(uint32_t id = 0)
    {
        mapNode = id;
        if (mesh.act(Action::Map, id))
            push(Page::Map);
        else
            notify("Position unavailable");
    }

    void mapKey(Key key)
    {
        if (key.code == 't' || key.code == 'T')
            return enterAtlas(mapNode);
        if (key.code == MAP_KEY || (key.code == Enter && key.held)) {
            mesh.act(Action::MapOptions);
            return;
        }
        switch (key.code) {
        case 'm':
        case 'M':
            mapNode = 0;
            break;
        case 'n':
        case 'N':
            mapNode = fleet.nextPeer(mapNode);
            if (!mapNode)
                notify("No peers in view");
            break;
        case Enter:
            zoom = !zoom;
            break;
        case Up:
            mesh.act(zoom ? Action::ZoomIn : Action::PanUp);
            break;
        case Down:
            mesh.act(zoom ? Action::ZoomOut : Action::PanDown);
            break;
        case Left:
            mesh.act(Action::PanLeft);
            break;
        case Right:
            mesh.act(Action::PanRight);
            break;
        case '+':
        case '=':
            mesh.act(Action::ZoomIn);
            break;
        case '-':
            mesh.act(Action::ZoomOut);
            break;
        case 'c':
        case 'C':
            mapNode = 0;
            mesh.act(Action::Center);
            break;
        default:
            break;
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
        case Page::Filters:
            filter = static_cast<Filter>(i);
            ids.clear();
            back();
            cursor.index = 0;
            break;
        case Page::Channels:
            selectChat(channelAt(i));
            break;
        case Page::Chats:
            selectChat(mesh.chatAt(i));
            break;
        case Page::Quick: {
            const auto *reply = mesh.reply(i);
            if (!reply || !mesh.editor.insert(reply))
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
        if (page == Page::Legend) {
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
            } else if (code >= '0' && code <= '9' && pin.size() < 8) {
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
        if (page == Page::Info && code == Enter)
            return back();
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
        if (page == Page::Home && (code == 'm' || code == 'M'))
            return enterAtlas(0);
        if (page == Page::Map)
            return mapKey(key);
        if (code == MAP_KEY) {
            if (page == Page::Detail)
                return openMap(selectedNode);
            if (page == Page::Nodes && cursor.index < ids.size())
                return openMap(ids[cursor.index]);
            home();
            return openMap();
        }
        if (page == Page::Chat) {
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
            if (page == Page::Nodes && !neighbors)
                return push(Page::Filters, static_cast<unsigned>(filter));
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
    explicit Screen(Mesh &source) : mesh(source) {}

    const Raster *tick(Key key, bool force)
    {
        const bool locked = mesh.redacted();
        const bool pair = !locked && mesh.pairing();
        if (pair != pairing) {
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
            f.name = "Locked";
            ready = display.render(f);
            return ready ? display.data() : nullptr;
        }
        if (cursor.page == Page::Work && mesh.status().locked) {
            home();
            force = true;
        }
        if (key.code) {
            handle(key);
            force = true;
        }
        if (notice && elapsed(noticeStart) >= 1800) {
            notice = nullptr;
            force = true;
        }
        if (!force && ready && elapsed(lastUpdate) < 1000) {
            if (animation.empty() || elapsed(iconTick) < 200)
                return nullptr;
            iconTick = ticks();
            display.data()->begin();
            display.icon(animation[(iconTick / 200) % animation.size()], iconX, iconY, true, true);
            return display.data();
        }
        refresh();
        bool mapChanged = false;
        if (cursor.page == Page::Map) {
            if (!display.prepare(slint::Tiles))
                return nullptr;
            mapChanged = mesh.tiles(*display.data()->map, legendShown || !display.wasTiles(), display.roadIndex());
        }
        ready = renderPage();
        if (!ready)
            return nullptr;
        if (cursor.page == Page::Legend) {
            if (!legendShown || force) {
                carto::key(*display.data()->map);
                display.data()->mapChanged();
            }
            legendShown = true;
            return display.data();
        }
        legendShown = false;
        if (cursor.page == Page::Map || cursor.page == Page::Atlas) {
            const bool offline = cursor.page == Page::Atlas;
            if (mapChanged)
                display.data()->mapChanged();
            const auto *camera = offline ? &atlas.view : mesh.mapView();
            if (camera)
                fleet.update(*display.data(), *camera, mesh.nodes(), mesh.status().own, offline ? atlas.target : mapNode,
                             ticks(), offline);
        }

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
            if (selected && strip.size() > 1) {
                animation = strip;
                iconX = x;
                iconY = y;
                iconTick = ticks();
            }
            display.icon(mask, x, y, selected);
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
        title = neighbors ? "Neighbors / Direct" : std::string("Nodes / ") + FILTERS[static_cast<unsigned>(filter)];
        break;
    case Page::Filters:
        title = "Node filter";
        break;
    case Page::Channels:
        title = "Channels";
        break;
    case Page::Chats:
        title = "Chats";
        extra = format("%u new", s.unread);
        break;
    case Page::Quick:
        title = "Quick replies";
        extra = name(recipient);
        break;
    case Page::Roles:
        title = "Role / reboot";
        break;
    case Page::Settings:
        title = "Settings";
        break;
    case Page::Tools:
        title = "Tools";
        break;
    default:
        return;
    }
    if (insertAfterOpen)
        title = "Choose a chat";
    p.title(title, extra);
    if (!n) {
        const char *empty = page == Page::Nodes      ? "No matching nodes"
                            : page == Page::Channels ? "No active channels"
                            : page == Page::Quick    ? "No replies configured"
                                                     : "No messages yet";
        p.empty(empty, page == Page::Chats                 ? "Press Enter to choose a channel"
                       : page == Page::Nodes && !neighbors ? "Right opens the node filter"
                                                           : "Back to return");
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
            if (node)
                p.row(y, height, selected, icons::Node, shortName(*node) + "   " + node->user.long_name,
                      node->rssi ? format("%d dBm", node->rssi) : "",
                      distance(find(s.own), *node) + "  /  " + hops(node->hopsAway) + "  /  " + age(s.now, node->lastHeard));
            break;
        }
        case Page::Filters:
            p.row(y, height, selected, i == static_cast<unsigned>(filter) ? Icon{icons::Check} : FILTER_ICONS[i], FILTERS[i],
                  i == static_cast<unsigned>(filter) ? "On" : "");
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
                p.row(y, height, selected, icon, name(id), format("CH %u", id), label);
                break;
            }
            const auto *history = mesh.history(id);
            std::string last = "No messages";
            if (history && history->size())
                last = history->at(history->size() - 1).text.c_str();
            p.row(y, height, selected, id < CHANNELS ? icons::Channel : icons::Chat, name(id),
                  id < CHANNELS ? format("CH %u", id) : "Direct", last);
            break;
        }
        case Page::Quick:
            p.row(y, height, selected, icons::Chat, value(mesh.reply(i)));
            break;
        case Page::Roles:
            p.row(y, height, selected, icons::Role, ROLES[i]);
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
                current = s.timeout ? format("%d s", s.timeout) : "Off";
                break;
            case 3:
                current = s.alerts ? "On" : "Off";
                break;
            case 4:
                current = value(s.role);
                break;
            case 5:
                current = "M9";
                break;
            }
            p.row(y, height, selected, SETTINGS_ICONS[i], SETTINGS[i], current);
            break;
        }
        case Page::Tools:
            p.row(y, height, selected, TOOL_ICONS[i], TOOLS[i]);
            break;
        default:
            break;
        }
    }
    if (page == Page::Nodes)
        p.footer("Back", neighbors ? "Up" : "> Filter", neighbors ? "Down" : "Map", "Details");
    else if (page == Page::Chats)
        p.footer("Back", "> Channel", "Preset", n ? "Open" : "Channels");
    else if (page == Page::Quick)
        p.footer("Back", "Up", "Down", "Insert");
    else
        p.footer("Back", "Up", "Down", "Select");
}

std::array<std::string, 6> Screen::metrics(const Status &s, const NodeRecord &node) const
{
    const auto battery = node.deviceMetrics.battery_level;
    return {distance(find(s.own), node), hops(node.hopsAway), node.rssi ? format("%d dBm", node.rssi) : "--",
            node.rssi ? format("%.1f dB", node.snr) : "--",
            node.hasDeviceMetrics ? battery > 100 ? "External" : format("%u%%", battery) : "--", name(node.channel)};
}

void Screen::message(const ChatHistory::Entry &entry, std::string &meta, std::string &body) const
{
    body = entry.text.c_str();
    meta = entry.sent ? std::string("Me  ") + delivery(entry) : name(entry.node);
    const auto newline = body.find('\n');
    if (newline < 22 && body.substr(0, newline).find(':') != std::string::npos) {
        if (entry.sent)
            meta += "  " + body.substr(0, newline);
        else
            meta = (recipient < CHANNELS ? "" : meta + "  ") + body.substr(0, newline);
        body.erase(0, newline + 1);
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
        width -= advance(prefix, start);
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
