#ifdef M9_FLIPCTL_FOCUS
#include "FlipCtl.h"
#include "FlipCtlPaint.h"
#include "MeshWork.h"
#ifdef M9_SLINT
#include "slint/Atlas.h"
#include "slint/Display.h"
#include "slint/ListFrame.h"
#endif
#include "input/DiacriticRotation.h"
#include <cmath>
#include <cstdio>
#include <ctime>

namespace flipctl
{
namespace
{
constexpr uint32_t CHAT_KEY = 0x100;
constexpr uint32_t HOME_KEY = 0x101;
constexpr uint32_t REPLY_KEY = 0x102;
constexpr uint32_t PING_KEY = 0x103;
constexpr uint32_t MAP_KEY = 0x104;
constexpr uint32_t GPS_KEY = 0x105;
constexpr uint32_t NO_ID = UINT32_MAX;
constexpr unsigned CHANNELS = 8;
constexpr size_t MAX_BYTES = 220;
constexpr unsigned VISIBLE = 5;
enum class Page { Home, Nodes, Filters, Detail, Channels, Chats, Chat, Quick, Map, Work, Settings, Tools, Reader, Atlas };
enum class Filter { All, Online, Direct, Location, Key };

const char *const FILTERS[] = {"All nodes", "Online", "Direct", "Has position", "Has public key"};
const char *const TOOLS[] = {"Mesh detector", "Signal scanner", "Trace route", "Neighbors", "Statistics", "Packet log"};
const char *const SETTINGS[] = {"Tools", "Brightness", "Screen timeout", "Message alert", "Device role", "All settings"};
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
    IconAnimation animation;
    lv_obj_t *root = nullptr;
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
    bool inNative = false;
    bool classic = false;
    bool insertAfterOpen = false;
    bool returnFromSetting = false;
    bool neighbors = false;
    size_t readPage = 0;
    std::vector<std::string> pages;
    std::array<int, 36> signal{};
    unsigned samples = 0;
    uint32_t lastSample = 0;
    std::string savedDraft;
    uint32_t savedId = NO_ID;
    struct Key {
        uint32_t code;
        bool held;
    };
    std::array<Key, 12> keys{};
    unsigned pending = 0;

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
        noticeStart = lv_tick_get();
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
#ifdef M9_SLINT
        rendered = !lv_obj_is_hidden(root) && renderPage();
#endif
        lv_obj_invalidate(root);
        lastUpdate = lv_tick_get();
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
        inNative = neighbors = returnFromSetting = false;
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
            std::string oldText = lv_textarea_get_text(mesh.input());
            lv_textarea_set_text(mesh.input(), savedId == id ? savedDraft.c_str() : "");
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
        auto *input = mesh.input();
        const char *draft = lv_textarea_get_text(input);
        if (!*draft)
            return notify("Type a message first");
        if (strlen(draft) > MAX_BYTES)
            return notify("Message too long");
        if (!mesh.status().tx)
            return notify("Radio TX disabled");
        if (mesh.panel() != Panel::Chat || mesh.chatId() != recipient ||
            (recipient < CHANNELS ? !mesh.channelName(recipient) : !find(recipient) || find(recipient)->unmessagable))
            return notify("Recipient unavailable");
        lv_obj_send_event(input, LV_EVENT_READY, nullptr);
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
            if (!text.empty() && text.front() == '\n')
                text.erase(0, 1);
        }
        if (!pages.empty()) {
            readPage = 0;
            push(Page::Reader);
        }
    }

    void chatKey(uint32_t code)
    {
        auto *input = mesh.input();
        const auto *history = mesh.history(recipient);
        if (code == LV_KEY_ENTER)
            return send();
        if (code == LV_KEY_UP) {
            if (history && messageOffset + 1 < history->size())
                ++messageOffset;
        } else if (code == LV_KEY_DOWN) {
            if (messageOffset)
                --messageOffset;
        } else if (code == LV_KEY_BACKSPACE)
            lv_textarea_delete_char(input);
        else if (code == LV_KEY_LEFT)
            lv_textarea_cursor_left(input);
        else if (code == LV_KEY_RIGHT)
            lv_textarea_cursor_right(input);
        else if (code == LV_KEY_CUSTOM_DIACRITIC)
            DiacriticRotation::rotatePreviousCharacter(input);
        else if (code >= 32 && code < 127) {
            if (strlen(lv_textarea_get_text(input)) >= MAX_BYTES)
                return notify("Message too long");
            lv_textarea_add_char(input, code);
        }
    }

#ifdef M9_SLINT
#include "slint/Screen.inc"
#include "slint/Pages.inc"
#endif

    void openMap(uint32_t id = 0)
    {
#ifdef M9_SLINT
        mapNode = id;
#endif
        if (mesh.act(Action::Map, id))
            push(Page::Map);
        else
            notify("Position unavailable");
    }

    void mapKey(Key key)
    {
#ifdef M9_SLINT
        if (key.code == 't' || key.code == 'T')
            return enterAtlas(mapNode);
#endif
        if (key.code == MAP_KEY || (key.code == LV_KEY_ENTER && key.held)) {
            mesh.act(Action::MapOptions);
            return;
        }
        switch (key.code) {
        case LV_KEY_ENTER:
            zoom = !zoom;
            break;
        case LV_KEY_UP:
            mesh.act(zoom ? Action::ZoomIn : Action::PanUp);
            break;
        case LV_KEY_DOWN:
            mesh.act(zoom ? Action::ZoomOut : Action::PanDown);
            break;
        case LV_KEY_LEFT:
            mesh.act(Action::PanLeft);
            break;
        case LV_KEY_RIGHT:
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
                return native(Action::Settings);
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
            auto *input = mesh.input();
            const auto *reply = mesh.reply(i);
            if (!reply || strlen(reply) + strlen(lv_textarea_get_text(input)) > MAX_BYTES)
                return notify("Reply does not fit");
            lv_textarea_add_text(input, reply);
            back();
            break;
        }
        case Page::Settings:
            if (i == 0 && !mesh.status().locked)
                push(Page::Tools);
            else
                native(SETTINGS_ACTIONS[i]);
            break;
        case Page::Tools:
            if (i == 3) {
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
        inNative = mesh.act(action, id);
        returnFromSetting = inNative && action >= Action::Brightness && action <= Action::Role && !mesh.status().locked;
        if (!inNative)
            notify("Option unavailable");
    }

    void handle(Key key)
    {
        notice = nullptr;
        const auto code = key.code;
        const Page page = cursor.page;
        if (mesh.panel() == Panel::Tool && code == LV_KEY_ESC) {
            mesh.act(Action::Home);
            inNative = false;
            return;
        }
        if (code == HOME_KEY)
            return home();
        if (page == Page::Home && code == LV_KEY_ENTER && key.held) {
            classic = mesh.act(Action::Classic);
            return;
        }
        if (page == Page::Work && code != MAP_KEY && code != CHAT_KEY && code != REPLY_KEY) {
            if (mesh.status().locked || !meshwork::key(mesh, code))
                back();
            return;
        }
        if (code == LV_KEY_ESC)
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
#ifdef M9_SLINT
        if (page == Page::Atlas)
            return atlasKey(key);
        if (page == Page::Home && (code == 'm' || code == 'M'))
            return enterAtlas(0);
#endif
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
            if (key.held && code == LV_KEY_ENTER)
                return readMessage();
            return chatKey(code);
        }
        if (page == Page::Reader) {
            if (code == LV_KEY_ENTER)
                return back();
            if ((code == LV_KEY_UP || code == LV_KEY_LEFT) && readPage)
                --readPage;
            if ((code == LV_KEY_DOWN || code == LV_KEY_RIGHT) && readPage + 1 < pages.size())
                ++readPage;
            return;
        }
        if (code == LV_KEY_LEFT)
            return back();
        if (code == LV_KEY_RIGHT) {
            if (page == Page::Nodes && !neighbors)
                return push(Page::Filters, static_cast<unsigned>(filter));
            if (page == Page::Detail)
                return native(Action::Route, selectedNode);
            if (page == Page::Chats)
                return push(Page::Channels);
        }
        if (code == LV_KEY_ENTER || code == LV_KEY_RIGHT)
            return choose();
        unsigned n = count();
        if (n && code == LV_KEY_UP)
            cursor.index = (cursor.index + n - 1) % n;
        if (n && code == LV_KEY_DOWN)
            cursor.index = (cursor.index + 1) % n;
    }

    void draw(Paint &p);
    void drawLegacy(Paint &p, const Status &s);
    void dashboard(Paint &p, const Status &s);
    template <class Painter> void list(Painter &p, const Status &s);
    static constexpr const char *METRICS[] = {"Distance", "Route", "RSSI", "SNR", "Battery", "Channel"};
    std::array<std::string, 6> metrics(const Status &s, const NodeRecord &node) const;
    void message(const ChatHistory::Entry &entry, std::string &meta, std::string &body) const;
    static std::string draftLine(std::string draft, unsigned pos);
    void detail(Paint &p, const Status &s);
    void conversation(Paint &p);

  public:
    explicit Screen(Mesh &source) : mesh(source) {}

    bool consume(Key key)
    {
        if (!root || key.code == GPS_KEY || key.code == PING_KEY)
            return false;
        const Panel panel = mesh.panel();
        if (classic) {
            if (key.code == HOME_KEY && panel != Panel::Dialog) {
                classic = false;
                draftOwner = mesh.chatId();
            }
            return false;
        }
        if (panel == Panel::Tool) {
            if (key.code != LV_KEY_ESC)
                return false;
        } else if (lv_obj_is_hidden(root) || panel == Panel::Dialog || panel == Panel::Native || panel == Panel::Controller)
            return false;
        if (pending < keys.size())
            keys[pending++] = key;
        return true;
    }

    void tick(lv_obj_t *screen, lv_obj_t *firstDialog)
    {
        if (!root) {
            root = lv_obj_create(screen);
            lv_obj_remove_style_all(root);
            lv_obj_set_clickable(root, false);
            lv_obj_set_scrollable(root, false);
            lv_obj_set_size(root, WIDTH, HEIGHT);
            lv_obj_set_pos(root, 0, 0);
            lv_obj_move_to_index(root, lv_obj_get_index(firstDialog));
            lv_obj_add_event_cb(
                root,
                [](lv_event_t *event) {
                    auto *self = static_cast<Screen *>(lv_event_get_user_data(event));
                    Paint paint(event, self->animation);
                    self->draw(paint);
                },
                LV_EVENT_DRAW_MAIN, this);
            lv_obj_add_event_cb(
                root, [](lv_event_t *event) { static_cast<Screen *>(lv_event_get_user_data(event))->root = nullptr; },
                LV_EVENT_DELETE, this);
            lv_obj_set_hidden(root, true);
        }
        if (classic)
            return;
        auto panel = mesh.panel();
        if (panel == Panel::Controller && returnFromSetting) {
            mesh.act(Action::Home);
            inNative = returnFromSetting = false;
            panel = mesh.panel();
        }
        if (panel == Panel::Native || panel == Panel::Controller || panel == Panel::Dialog) {
            pending = 0;
            lv_obj_set_hidden(root, true);
            inNative |= panel != Panel::Dialog;
            return;
        }
        if (cursor.page == Page::Work && mesh.status().locked)
            home();
        const bool returning = lv_obj_is_hidden(root);
        if (panel == Panel::Home && (inNative || cursor.page == Page::Chat || cursor.page == Page::Quick ||
                                     cursor.page == Page::Reader || cursor.page == Page::Map))
            home();
        if (panel == Panel::Chat && (mesh.chatId() != recipient ||
                                     (cursor.page != Page::Chat && cursor.page != Page::Quick && cursor.page != Page::Reader))) {
            cursor = {};
            depth = 0;
            inNative = false;
            enterChat(mesh.chatId());
        }
        if (panel == Panel::Map && cursor.page != Page::Map) {
            cursor = {};
            depth = 0;
            push(Page::Map);
        }
        if (returning)
            lv_obj_set_hidden(root, false);
        const bool changed = pending != 0;
        for (unsigned i = 0; i < pending; ++i) {
            handle(keys[i]);
            const auto next = mesh.panel();
            if (classic || next == Panel::Native || next == Panel::Controller || next == Panel::Dialog) {
                lv_obj_set_hidden(root, true);
                break;
            }
        }
        pending = 0;
        if (notice && lv_tick_elaps(noticeStart) > 1800) {
            notice = nullptr;
            lv_obj_invalidate(root);
        }
        if (returning || changed) {
            animation = {};
            animation.lastTick = lv_tick_get();
        } else if (panel == Panel::Home) {
            animation.advance(root);
        }
        if (returning || changed || lv_tick_elaps(lastUpdate) >= 1000)
            refresh();
    }
};

Screen *active = nullptr;
} // namespace

bool consume(uint32_t key, bool held)
{
    return active && active->consume({key, held});
}

void update(Mesh &mesh, lv_obj_t *screen, lv_obj_t *firstDialog)
{
    static Screen display(mesh);
    active = &display;
    display.tick(screen, firstDialog);
}

namespace
{
void Screen::draw(Paint &p)
{
    const auto s = mesh.status();
    if (mesh.panel() == Panel::Tool) {
        p.box(0, 0, WIDTH, 24);
        const unsigned tool = cursor.page == Page::Detail ? 2 : std::min(cursor.index, 5U);
        p.icon(TOOL_ICONS[tool], 6, 5, false, AMBER);
        p.text(26, 3, 204, TOOLS[tool], 16, AMBER);
        p.right(314, 5, 82, "Back", 12, AMBER);
        return;
    }
#ifdef M9_SLINT
    if (rendered) {
        display.draw(p, cursor.page == Page::Map);
        const bool home = cursor.page == Page::Home;
        const int pitch = home ? 24 : rowHeight;
        for (unsigned i = 0; i < rowIcons.size(); ++i) {
            const auto strip = home ? ICONS[i] : rowIcons[i];
            const bool selected = home ? i == cursor.index : int(i) == activeRow;
            if (!strip.empty())
                p.icon(strip, 11 + (14 - int(strip.front().header.w)) / 2,
                       (home ? 71 : rowTop) + i * pitch + (pitch - int(strip.front().header.h)) / 2, selected,
                       selected ? AMBER : INK);
        }
    } else
#endif
    {
        drawLegacy(p, s);
    }
    if (notice) {
        p.box(14, 182, 292, 33, INK, 4);
        p.text(18, 190, 284, notice, 14, AMBER, LV_TEXT_ALIGN_CENTER);
    }
}

void Screen::drawLegacy(Paint &p, const Status &s)
{
    if (cursor.page != Page::Map)
        p.box(0, 0, WIDTH, HEIGHT, AMBER);
    p.box(0, 0, WIDTH, 16);
    for (int i = 0; i < 5; ++i)
        p.box(4 + i * 2, 8 - i, 1, 3 + i, s.tx ? AMBER : LINE);
    p.text(19, 0, 78, value(s.region), 12, AMBER);
    p.text(99, 0, 43, s.tx ? (s.gps ? "GPS" : "") : "RX", 12, AMBER);
    char clock[12] = "--:--";
    if (s.now) {
        const time_t stamp = s.now;
        std::tm local{};
        if (localtime_r(&stamp, &local))
            strftime(clock, sizeof(clock), "%H:%M", &local);
    }
    p.text(139, 0, 42, clock, 12, AMBER, LV_TEXT_ALIGN_CENTER);
    p.right(247, 0, 62, format("MSG %u", s.unread), 12, AMBER);
    p.right(294, 0, 45, value(s.battery), 12, AMBER);
    p.icon(icons::Battery, 302, 3, false, AMBER);
    if (s.battery && s.battery[0] >= '0' && s.battery[0] <= '9')
        p.box(304, 5, (std::clamp(atoi(s.battery), 0, 100) + 5) / 10, 5, AMBER);
    if (s.charging) {
        p.icon(icons::BoltOutline, 302, 3);
        p.icon(icons::Bolt, 302, 3, false, AMBER);
    }
    switch (cursor.page) {
    case Page::Work:
        meshwork::draw(p);
        break;
    case Page::Home:
        dashboard(p, s);
        break;
    case Page::Detail:
        detail(p, s);
        break;
    case Page::Chat:
        conversation(p);
        break;
    case Page::Reader:
        p.title(name(recipient), format("%u / %u", static_cast<unsigned>(readPage + 1), static_cast<unsigned>(pages.size())));
        if (readPage < pages.size())
            p.text(12, 42, 296, pages[readPage], 14, INK, LV_TEXT_ALIGN_LEFT, 168);
        p.footer("Back", "Prev", "Next", "Close");
        break;
#ifdef M9_SLINT
    case Page::Atlas:
        p.title("Map / Nodes", "Offline");
        p.text(12, 86, 296, "Map unavailable. Esc to return.", 14);
        p.footer("Back", "", "", "T Tiles");
        break;
#endif
    case Page::Map:
        p.title("Map", format("Z%d / %s", s.zoom, zoom ? "Zoom" : "Pan"));
        p.footer("Back", "C Center", "Map opts", zoom ? "Pan" : "Zoom");
        break;
    default:
        list(p, s);
        break;
    }
}

void Screen::dashboard(Paint &p, const Status &s)
{
    p.title("Meshtastic", "M9 / " + value(s.role));
    unsigned total = 0, nearby = 0, channels = 0;
    const NodeRecord *last = nullptr;
    for (const auto &item : mesh.nodes()) {
        const auto &node = item.second;
        if (node.id == s.own)
            continue;
        ++total;
        nearby += online(node, s.now);
        if (node.rssi && (!last || node.lastHeard > last->lastHeard))
            last = &node;
    }
    for (unsigned i = 0; i < CHANNELS; ++i)
        channels += mesh.channelName(i) != nullptr;

    for (int i = 0; i < 8; ++i) {
        p.box(9 + i * 2, 57 - 2 * i, 3, 4);
        p.box(23 + i * 2, 43 + 2 * i, 3, 4);
        if (i < 5)
            p.box(27 + i * 2, 51 - 2 * i, 3, 4);
        p.box(35 + i * 2, 43 + 2 * i, 3, 4);
    }
    p.text(57, 36, 159, value(s.name, "ThinkNode M9"), 16);
    p.text(57, 54, 159, value(s.preset), 12, MUTED);
    if (last) {
        p.right(311, 37, 94, format("%d dBm", last->rssi), 14);
        p.right(311, 54, 94, format("SNR %.1f dB", last->snr), 12, MUTED);
    } else {
        p.right(311, 44, 94, "No signal");
    }
    const NodeRecord *self = find(s.own);
    const auto gps = !s.gps                              ? "GPS off"
                     : self && self->position.satellites ? format("%u sats", self->position.satellites)
                                                         : "GPS";
    const std::string info[] = {s.locked ? "Locked" : meshwork::summary(),
                                s.restored ? format("%u new", s.unread) : "Syncing",
                                format("%u / %u online", nearby, total),
                                format("%u / 8", channels),
                                gps,
                                s.locked ? "Locked" : "Tools"};
    p.box(6, 69, 308, 1, LINE);
    for (unsigned i = 0; i < std::size(MENU); ++i)
        p.row(71 + i * 24, 24, cursor.index == i, ICONS[i], MENU[i], info[i]);
    p.footer("Chats", "Map", "Preset", "Open");
}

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
                current = "MUI";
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

void Screen::detail(Paint &p, const Status &s)
{
    const auto *node = find(selectedNode);
    p.title("Node details", node ? age(s.now, node->lastHeard) : "");
    if (node) {
        p.icon(icons::Node, 11, 47);
        p.text(33, 41, 90, shortName(*node), 20);
        p.right(312, 44, 185, value(node->user.long_name), 14);
        const auto items = metrics(s, *node);
        for (unsigned i = 0; i < items.size(); ++i) {
            p.box(8, 68 + i * 20, 304, 1, LINE);
            p.text(10, 71 + i * 20, 90, METRICS[i], 12);
            p.right(309, 70 + i * 20, 210, items[i], 14);
        }
        p.box(7, 190, 306, 24, SHADE, 4);
        p.text(12, 194, 75, "Signal", 12);
        if (!samples)
            p.right(304, 194, 182, "Waiting for data");
        for (unsigned i = 0; i < samples; ++i) {
            const int h = std::clamp((signal[i] + 135) / 5, 2, 18);
            p.box(302 - (samples - i - 1) * 6, 211 - h, 4, h);
        }
    } else {
        p.text(9, 108, 302, "Node no longer available", 16, INK, LV_TEXT_ALIGN_CENTER);
    }
    p.footer("Back", "Map", "> Route", "Chat");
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
    size_t at = 0;
    for (unsigned i = 0; i < pos && at < draft.size(); ++i) {
        ++at;
        while (at < draft.size() && (static_cast<unsigned char>(draft[at]) & 0xc0) == 0x80)
            ++at;
    }
    std::string visible = draft.substr(0, at);
    while (visible.size() && measure(visible.c_str(), 14) > 208) {
        size_t next = 1;
        while (next < visible.size() && (static_cast<unsigned char>(visible[next]) & 0xc0) == 0x80)
            ++next;
        visible.erase(0, next);
    }
    return visible + "|" + draft.substr(at);
}

void Screen::conversation(Paint &p)
{
    const auto *history = mesh.history(recipient);
    const size_t count = history ? history->size() : 0;
    const size_t end = count ? count - std::min(messageOffset, count - 1) : 0;
    p.title((recipient < CHANNELS ? "Channel / " : "Chat / ") + name(recipient),
            count ? format("%u / %u", static_cast<unsigned>(end), static_cast<unsigned>(count)) : "");
    if (!count)
        p.text(9, 95, 302, "No messages yet", 14, MUTED, LV_TEXT_ALIGN_CENTER);

    int bottom = 178;
    for (size_t i = end; i > 0 && bottom > 76; --i) {
        const auto &entry = history->at(i - 1);
        std::string meta, body;
        message(entry, meta, body);
        lv_point_t bounds;
        lv_text_get_size(&bounds, body.c_str(), font(14), 0, 0, 264, LV_TEXT_FLAG_NONE);
        if (bounds.y + 25 > 137) {
            meta = "Hold Enter to read full message";
            body.resize(wrappedPrefix(body, 264, 112));
        }
        const int width = std::clamp(std::max<int>(bounds.x, measure(meta.c_str(), 12)) + 18, 90, 282);
        const int height = std::min<int>(bounds.y + 25, 137);
        if (bottom - height < 37)
            break;
        const int x = entry.sent ? 314 - width : 6;
        bottom -= height;
        p.box(x, bottom, width, height, INK, 5, entry.sent ? 0 : 1);
        p.text(x + 8, bottom + 3, width - 16, meta, 12, entry.sent ? AMBER : MUTED);
        p.text(x + 8, bottom + 19, width - 16, body, 14, entry.sent ? AMBER : INK, LV_TEXT_ALIGN_LEFT, height - 21);
        bottom -= 4;
    }

    p.box(4, 182, 312, 33, INK, 5, 2);
    auto *input = mesh.input();
    std::string draft = lv_textarea_get_text(input);
    const auto pos = lv_textarea_get_cursor_pos(input);
    if (draft.empty()) {
        p.text(12, 190, 221, "Type a message...", 14, MUTED);
    } else {
        p.text(12, 190, 223, draftLine(draft, pos));
    }
    p.right(307, 191, 70, format("%u / 220", static_cast<unsigned>(draft.size())), 12, MUTED);
    p.footer("Back", "Preset", "Del", "Send");
}
} // namespace
} // namespace flipctl
#endif
