#include "CoopPopup.hpp"
#include "Coop.hpp"

#include <Geode/ui/GeodeUI.hpp>
#include <Geode/ui/Notification.hpp>

#include <algorithm>
#include <vector>

using namespace geode::prelude;

namespace {
    constexpr float WIDTH = 360.f;
    constexpr float HEIGHT = 270.f;

    // 방 목록 판의 크기와 줄 높이. 세 줄이 들어간다.
    constexpr float LIST_WIDTH = 320.f;
    constexpr float LIST_HEIGHT = 92.f;
    constexpr float ROW_HEIGHT = 28.f;
    constexpr std::size_t MAX_ROWS = 3;

    // GD 창들이 안쪽 목록 바탕으로 쓰는 어두운 둥근 판.
    CCNode* darkPanel(float width, float height) {
        auto panel = CCScale9Sprite::create("square02b_001.png", { 0.f, 0.f, 80.f, 80.f });
        panel->setContentSize({ width, height });
        panel->setColor({ 0, 0, 0 });
        panel->setOpacity(80);
        return panel;
    }

    CCLabelBMFont* smallText(char const* text, float scale = 0.45f) {
        auto label = CCLabelBMFont::create(text, "chatFont.fnt");
        label->setScale(scale);
        return label;
    }

    // 같은 크기로 맞춘 GD 기본 버튼.
    CCMenuItemSpriteExtra* textButton(
        char const* text, char const* texture, float scale,
        geode::Function<void(CCMenuItemSpriteExtra*)> action
    ) {
        auto sprite = ButtonSprite::create(text, "bigFont.fnt", texture, scale);
        return CCMenuItemExt::createSpriteExtra(sprite, std::move(action));
    }

    // 정보 단추. GD의 동그란 i 그림이 있으면 그걸 쓰고, 없으면 글자로.
    CCNode* infoSprite() {
        if (auto icon = CCSprite::createWithSpriteFrameName("GJ_infoIcon_001.png")) {
            icon->setScale(0.7f);
            return icon;
        }
        return ButtonSprite::create("?", "bigFont.fnt", "GJ_button_04.png", 0.5f);
    }
}

// --- 방 창 ---

bool CoopPopup::init() {
    if (!Popup::init(WIDTH, HEIGHT)) return false;

    this->setTitle("Co-op Editing");

    // 문제 생겼을 때 볼 것들은 여기 안에.
    auto infoMenu = CCMenu::create();
    infoMenu->setContentSize({ 30.f, 30.f });
    auto info = CCMenuItemExt::createSpriteExtra(infoSprite(), [](CCMenuItemSpriteExtra*) {
        if (auto popup = CoopInfoPopup::create()) popup->show();
    });
    info->setPosition({ 15.f, 15.f });
    infoMenu->addChild(info);
    m_mainLayer->addChildAtPosition(infoMenu, Anchor::TopLeft, ccp(20.f, -20.f));

    this->buildLobby();
    this->buildRoom();

    // 자동 접속을 꺼뒀어도 이 창을 열었다는 건 쓰겠다는 뜻이다.
    if (coop::state() == coop::State::Disconnected) coop::connect();
    coop::requestRoomList();
    this->tick(0.f);
    this->schedule(schedule_selector(CoopPopup::tick), 0.5f);
    return true;
}

void CoopPopup::buildLobby() {
    m_lobby = CCNode::create();
    m_lobby->setContentSize({ WIDTH, HEIGHT });
    m_mainLayer->addChildAtPosition(m_lobby, Anchor::BottomLeft, ccp(0.f, 0.f));

    auto header = CCLabelBMFont::create("Open rooms", "bigFont.fnt");
    header->setScale(0.38f);
    header->setColor({ 200, 220, 255 });
    m_lobby->addChildAtPosition(header, Anchor::Top, ccp(0.f, -46.f));

    auto panel = darkPanel(LIST_WIDTH, LIST_HEIGHT);
    m_lobby->addChildAtPosition(panel, Anchor::Top, ccp(0.f, -60.f - LIST_HEIGHT / 2.f));

    m_roomList = CCNode::create();
    m_roomList->setContentSize({ LIST_WIDTH, LIST_HEIGHT });
    m_roomList->setAnchorPoint({ 0.5f, 0.5f });
    m_lobby->addChildAtPosition(m_roomList, Anchor::Top, ccp(0.f, -60.f - LIST_HEIGHT / 2.f));

    m_listNote = smallText("Looking for rooms...", 0.55f);
    m_listNote->setOpacity(160);
    m_lobby->addChildAtPosition(m_listNote, Anchor::Top, ccp(0.f, -60.f - LIST_HEIGHT / 2.f));

    // 방 이름과 열쇠. 열쇠는 잠긴 방에 들어갈 때도 쓴다.
    m_nameInput = TextInput::create(190.f, "Room name", "bigFont.fnt");
    m_nameInput->setCommonFilter(CommonFilter::Any);
    m_nameInput->setMaxCharCount(32);
    m_nameInput->setString(coop::suggestedRoomName());
    m_lobby->addChild(m_nameInput);

    m_passwordInput = TextInput::create(110.f, "Password", "bigFont.fnt");
    m_passwordInput->setCommonFilter(CommonFilter::Any);
    m_passwordInput->setMaxCharCount(32);
    m_lobby->addChild(m_passwordInput);

    m_createMenu = CCMenu::create();
    m_createMenu->setContentSize({ 200.f, 34.f });
    m_createMenu->addChild(textButton("Create Room", "GJ_button_01.png", 0.7f, [this](CCMenuItemSpriteExtra*) {
        this->onCreate();
    }));
    m_createMenu->setLayout(RowLayout::create());
    m_lobby->addChild(m_createMenu);

    m_hostHint = smallText("To host your own level, open it and tap COOP in the editor", 0.42f);
    m_hostHint->setColor({ 200, 200, 200 });
    m_lobby->addChild(m_hostHint);

    m_connection = smallText("", 0.45f);
    m_lobby->addChildAtPosition(m_connection, Anchor::Bottom, ccp(0.f, 14.f));
}

// 레벨이 열려 있으면 방을 만들 수 있고, 아니면 들어가기만 할 수 있다.
// 할 수 없는 것은 꺼두지 않고 아예 치운다. 꺼진 버튼은 "고장 났다"로 읽힌다.
void CoopPopup::layoutLobby(bool canHost) {
    m_layoutDone = true;
    m_shownCanHost = canHost;

    auto at = [this](CCNode* node, float x, float y) {
        node->setPosition({ WIDTH / 2.f + x, y });
    };

    if (canHost) {
        m_nameInput->setVisible(true);
        at(m_nameInput, -62.f, 76.f);
        at(m_passwordInput, 100.f, 76.f);
        m_createMenu->setVisible(true);
        at(m_createMenu, 0.f, 40.f);
        m_hostHint->setVisible(false);
    } else {
        m_nameInput->setVisible(false);
        at(m_passwordInput, 0.f, 76.f);
        m_createMenu->setVisible(false);
        m_hostHint->setVisible(true);
        at(m_hostHint, 0.f, 44.f);
    }
}

void CoopPopup::buildRoom() {
    m_room = CCNode::create();
    m_room->setContentSize({ WIDTH, HEIGHT });
    m_mainLayer->addChildAtPosition(m_room, Anchor::BottomLeft, ccp(0.f, 0.f));

    m_roomName = CCLabelBMFont::create("...", "bigFont.fnt");
    m_roomName->setColor({ 120, 255, 120 });
    m_room->addChildAtPosition(m_roomName, Anchor::Top, ccp(0.f, -62.f));

    m_roomPeople = smallText("...", 0.6f);
    m_room->addChildAtPosition(m_roomPeople, Anchor::Top, ccp(0.f, -88.f));

    auto top = CCMenu::create();
    top->setContentSize({ 320.f, 36.f });
    top->addChild(textButton("Chat", "GJ_button_01.png", 0.65f, [](CCMenuItemSpriteExtra*) {
        if (auto popup = CoopChatPopup::create()) popup->show();
    }));
    m_followButton = textButton("Go to Partner", "GJ_button_02.png", 0.65f, [this](CCMenuItemSpriteExtra*) {
        if (!coop::hasPeerView()) return;
        coop::goToPeerView();
        this->onClose(nullptr);
    });
    top->addChild(m_followButton);
    top->setLayout(RowLayout::create()->setGap(12.f));
    m_room->addChildAtPosition(top, Anchor::Center, ccp(0.f, -8.f));

    auto bottom = CCMenu::create();
    bottom->setContentSize({ 320.f, 36.f });
    // 어긋났을 때 방의 내용을 다시 받아 맞춘다. 한 번 어긋나면 양쪽 다
    // "내 기억으로는 안 바뀌었다"고 여겨서 스스로는 못 돌아온다.
    bottom->addChild(textButton("Resync", "GJ_button_04.png", 0.6f, [](CCMenuItemSpriteExtra*) {
        if (!coop::inRoom()) return;
        coop::resyncFromRoom();
        Notification::create("Pulling the room's level again", NotificationIcon::Loading, 3.f)->show();
    }));
    bottom->addChild(textButton("Leave", "GJ_button_06.png", 0.6f, [](CCMenuItemSpriteExtra*) {
        coop::leaveRoom();
    }));
    bottom->setLayout(RowLayout::create()->setGap(12.f));
    m_room->addChildAtPosition(bottom, Anchor::Center, ccp(0.f, -50.f));

    auto note = smallText("Everything you build is shared live.", 0.42f);
    note->setColor({ 190, 190, 190 });
    m_room->addChildAtPosition(note, Anchor::Bottom, ccp(0.f, 18.f));
}

void CoopPopup::useTypedPassword() {
    coop::setRoomPassword(std::string(m_passwordInput->getString()));
}

void CoopPopup::rebuildRoomList() {
    auto rooms = coop::roomList();

    // 내용이 그대로면 다시 만들지 않는다. 누르는 도중에 버튼이 사라지면 곤란하다.
    std::string signature;
    for (auto const& room : rooms) {
        signature += fmt::format("{}:{}:{};", room.name, room.count, room.locked ? 1 : 0);
    }
    if (signature == m_shownRooms && !m_shownRooms.empty()) return;
    m_shownRooms = signature;

    m_roomList->removeAllChildren();

    std::size_t shown = 0;
    for (auto const& room : rooms) {
        if (shown >= MAX_ROWS) break;

        auto row = CCNode::create();
        row->setContentSize({ LIST_WIDTH, ROW_HEIGHT });
        row->setAnchorPoint({ 0.5f, 0.5f });
        row->setPosition({ LIST_WIDTH / 2.f, LIST_HEIGHT - 4.f - ROW_HEIGHT * (shown + 0.5f) });

        // 잠긴 방은 별표. 글꼴에 자물쇠 글자가 없다.
        auto name = CCLabelBMFont::create(
            fmt::format("{}{}", room.locked ? "* " : "", room.name).c_str(), "bigFont.fnt"
        );
        name->setAnchorPoint({ 0.f, 0.5f });
        name->limitLabelWidth(190.f, 0.42f, 0.2f);
        name->setPosition({ 10.f, ROW_HEIGHT / 2.f });
        row->addChild(name);

        auto people = smallText(fmt::format("{} in", room.count).c_str(), 0.5f);
        people->setColor(room.count > 0 ? ccColor3B{ 140, 255, 140 } : ccColor3B{ 170, 170, 170 });
        people->setPosition({ 230.f, ROW_HEIGHT / 2.f });
        row->addChild(people);

        auto menu = CCMenu::create();
        menu->setContentSize({ 60.f, ROW_HEIGHT });
        menu->setPosition({ LIST_WIDTH - 38.f, ROW_HEIGHT / 2.f });
        auto roomName = room.name;
        auto locked = room.locked;
        auto join = textButton("Join", "GJ_button_02.png", 0.45f, [this, roomName, locked](CCMenuItemSpriteExtra*) {
            this->askJoin(roomName, locked);
        });
        menu->addChild(join);
        menu->setLayout(RowLayout::create());
        row->addChild(menu);

        m_roomList->addChild(row);
        ++shown;
    }

    if (rooms.size() > MAX_ROWS) {
        auto more = smallText(fmt::format("and {} more", rooms.size() - MAX_ROWS).c_str(), 0.4f);
        more->setOpacity(150);
        more->setPosition({ LIST_WIDTH / 2.f, 4.f });
        m_roomList->addChild(more);
    }

    m_listNote->setVisible(shown == 0);
}

void CoopPopup::tick(float) {
    auto inRoom = coop::inRoom();
    m_lobby->setVisible(!inRoom);
    m_room->setVisible(inRoom);

    if (inRoom) {
        m_roomName->setString(coop::currentRoom().c_str());
        m_roomName->limitLabelWidth(300.f, 0.7f, 0.25f);

        auto peers = coop::peerCount();
        auto waiting = coop::pendingCount();
        if (waiting > 0) {
            m_roomPeople->setString(fmt::format("Loading {} objects...", waiting).c_str());
            m_roomPeople->setColor({ 255, 220, 90 });
        } else if (peers <= 0) {
            m_roomPeople->setString("Waiting for a partner to join");
            m_roomPeople->setColor({ 255, 220, 90 });
        } else {
            m_roomPeople->setString(
                peers == 1 ? "You and 1 partner" : fmt::format("You and {} partners", peers).c_str()
            );
            m_roomPeople->setColor({ 255, 255, 255 });
        }

        m_followButton->setEnabled(coop::hasPeerView());
        m_followButton->setOpacity(coop::hasPeerView() ? 255 : 120);
        return;
    }

    auto canHost = coop::canHost();
    if (!m_layoutDone || canHost != m_shownCanHost) this->layoutLobby(canHost);

    switch (coop::state()) {
        case coop::State::Connected:
            m_connection->setString("");
            m_listNote->setString("No rooms yet");
            break;
        case coop::State::Connecting: {
            auto error = coop::lastError();
            m_connection->setString(error.empty() ? "Connecting to the server..." : error.c_str());
            m_connection->setColor({ 255, 220, 90 });
            m_listNote->setString("Connecting...");
            break;
        }
        case coop::State::Disconnected:
            m_connection->setString("Not connected");
            m_connection->setColor({ 255, 120, 120 });
            m_listNote->setString("Not connected");
            break;
    }
    m_connection->limitLabelWidth(320.f, 0.45f, 0.2f);

    coop::requestRoomList();
    this->rebuildRoomList();
}

void CoopPopup::onCreate() {
    if (!coop::canHost()) return;

    auto room = std::string(m_nameInput->getString());
    if (room.empty()) {
        room = coop::suggestedRoomName();
        m_nameInput->setString(room);
    }

    this->useTypedPassword();
    coop::createRoom(room);
}

// 남의 방에 들어가면 화면이 그 방의 레벨로 넘어간다.
// 내 레벨을 건드리지는 않지만, 하던 일이 끊기므로 먼저 물어본다.
void CoopPopup::askJoin(std::string const& name, bool locked) {
    if (locked && m_passwordInput->getString().empty()) {
        Notification::create("That room is locked - type its password first", NotificationIcon::Warning, 4.f)->show();
        return;
    }

    auto note = fmt::format(
        "Join <cy>{}</c>?\n\n"
        "You will build in a temporary copy of that level.\n"
        "It is deleted when you leave, and your own levels are not touched.",
        name
    );

    geode::createQuickPopup(
        "Join Room", note, "Cancel", "Join",
        [this, name](FLAlertLayer*, bool joined) {
            if (!joined) return;
            this->useTypedPassword();
            coop::joinRoom(name);
            this->onClose(nullptr);
        }
    );
}

CoopPopup* CoopPopup::create() {
    auto ret = new CoopPopup();
    if (ret->init()) {
        ret->autorelease();
        return ret;
    }
    delete ret;
    return nullptr;
}

// --- 정보 창 ---

bool CoopInfoPopup::init() {
    if (!Popup::init(320.f, 210.f)) return false;

    this->setTitle("Co-op Details", "goldFont.fnt", 0.6f);

    m_versionLabel = smallText("...", 0.5f);
    m_mainLayer->addChildAtPosition(m_versionLabel, Anchor::Top, ccp(0.f, -48.f));

    // 내 쪽과 상대 쪽이 각각 얼마나 주고받고 있는지. 어긋났을 때 어디가 끊겼는지 본다.
    auto panel = darkPanel(290.f, 56.f);
    m_mainLayer->addChildAtPosition(panel, Anchor::Center, ccp(0.f, 6.f));

    m_myStatsLabel = smallText("...", 0.42f);
    m_myStatsLabel->setColor({ 255, 220, 120 });
    m_mainLayer->addChildAtPosition(m_myStatsLabel, Anchor::Center, ccp(0.f, 16.f));

    m_peerStatsLabel = smallText("", 0.42f);
    m_peerStatsLabel->setColor({ 150, 220, 255 });
    m_mainLayer->addChildAtPosition(m_peerStatsLabel, Anchor::Center, ccp(0.f, -4.f));

    auto menu = CCMenu::create();
    menu->setContentSize({ 290.f, 34.f });

    m_updateButton = textButton("Update", "GJ_button_01.png", 0.55f, [](CCMenuItemSpriteExtra*) {
        if (coop::isUpdating()) return;
        geode::createQuickPopup(
            "Update Mod",
            "Download the newest build and replace this mod?\n\n"
            "You are on <cy>" + coop::modVersion() + "</c>.\n"
            "It takes effect after you <cg>restart GD</c>.",
            "Cancel", "Update",
            [](FLAlertLayer*, bool go) {
                if (go) coop::updateMod();
            }
        );
    });
    menu->addChild(m_updateButton);

    menu->addChild(textButton("Settings", "GJ_button_04.png", 0.55f, [](CCMenuItemSpriteExtra*) {
        geode::openSettingsPopup(Mod::get());
    }));

    // 기기 두 대 없이 커서, 채팅, 선택 표시를 확인해보는 용도. 만드는 사람에게만.
    if (coop::isTester()) {
        m_soloButton = textButton("Solo Test", "GJ_button_05.png", 0.55f, [](CCMenuItemSpriteExtra*) {
            auto on = !coop::soloTest();
            coop::setSoloTest(on);
            Notification::create(
                on ? "Solo test on - your cursor and chat come back as Echo" : "Solo test off",
                NotificationIcon::Info, 4.f
            )->show();
        });
        menu->addChild(m_soloButton);
    }

    menu->setLayout(RowLayout::create()->setGap(10.f));
    m_mainLayer->addChildAtPosition(menu, Anchor::Bottom, ccp(0.f, 28.f));

    this->tick(0.f);
    this->schedule(schedule_selector(CoopInfoPopup::tick), 1.f);
    return true;
}

void CoopInfoPopup::tick(float) {
    // 파일과 도는 코드가 어긋났으면 그것부터 알려야 한다.
    if (coop::binaryIsStale()) {
        m_versionLabel->setString(fmt::format(
            "Running {} - restart GD to finish updating", coop::builtVersion()
        ).c_str());
        m_versionLabel->setColor({ 255, 120, 120 });
    } else {
        auto server = coop::serverVersion();
        m_versionLabel->setString(fmt::format(
            "Mod {}   Server {}", coop::modVersion(), server.empty() ? "-" : server
        ).c_str());
        m_versionLabel->setColor({ 200, 200, 200 });
    }
    m_versionLabel->limitLabelWidth(290.f, 0.5f, 0.2f);

    m_myStatsLabel->setString(fmt::format("me  {}", coop::diagnostics()).c_str());
    m_myStatsLabel->limitLabelWidth(280.f, 0.42f, 0.2f);

    auto theirs = coop::peerStats();
    m_peerStatsLabel->setString(theirs.empty() ? "partner  -" : theirs.c_str());
    m_peerStatsLabel->limitLabelWidth(280.f, 0.42f, 0.2f);

    m_updateButton->setEnabled(!coop::isUpdating());

    if (m_soloButton) {
        m_soloButton->setColor(coop::soloTest() ? ccColor3B{ 120, 255, 120 } : ccColor3B{ 255, 255, 255 });
    }
}

CoopInfoPopup* CoopInfoPopup::create() {
    auto ret = new CoopInfoPopup();
    if (ret->init()) {
        ret->autorelease();
        return ret;
    }
    delete ret;
    return nullptr;
}

// --- 받는 중 창 ---

bool CoopLoadingPopup::init() {
    if (!Popup::init(300.f, 140.f)) return false;

    this->setTitle("Loading Level", "goldFont.fnt", 0.6f);
    // 받는 도중에 편집하면 받는 것과 뒤섞인다. 닫지 못하게 한다.
    if (m_closeBtn) m_closeBtn->setVisible(false);

    m_countLabel = smallText("...", 0.55f);
    m_mainLayer->addChildAtPosition(m_countLabel, Anchor::Center, ccp(0.f, 10.f));

    // 막대 두 장. 바탕은 어둡게, 그 위에 밝은 것을 늘려 채운다.
    auto track = CCLayerColor::create({ 0, 0, 0, 120 }, 220.f, 10.f);
    track->ignoreAnchorPointForPosition(false);
    track->setAnchorPoint({ 0.f, 0.5f });
    m_mainLayer->addChildAtPosition(track, Anchor::Center, ccp(-110.f, -14.f));

    m_barFill = CCLayerColor::create({ 90, 220, 120, 230 }, 1.f, 10.f);
    m_barFill->ignoreAnchorPointForPosition(false);
    m_barFill->setAnchorPoint({ 0.f, 0.5f });
    m_mainLayer->addChildAtPosition(m_barFill, Anchor::Center, ccp(-110.f, -14.f));

    auto note = smallText("Big levels take a moment", 0.38f);
    note->setOpacity(140);
    m_mainLayer->addChildAtPosition(note, Anchor::Bottom, ccp(0.f, 16.f));

    this->tick(0.f);
    this->schedule(schedule_selector(CoopLoadingPopup::tick), 0.1f);
    return true;
}

void CoopLoadingPopup::tick(float) {
    auto left = coop::pendingCount();
    // 받는 도중에 연결이 끊기면 줄이 줄지 않는다. 닫는 단추가 없는 창이라
    // 그대로 두면 갇힌다. 방 밖이 되면 일단 닫는다. 다시 붙으면 또 뜬다.
    if (left <= 0 || !coop::inRoom()) {
        this->onClose(nullptr);
        return;
    }

    // 전체 개수를 미리 알 수 없어서, 지금까지 본 가장 큰 값을 전체로 삼는다.
    if (left > m_mostSeen) m_mostSeen = left;

    m_countLabel->setString(fmt::format("{} objects left", left).c_str());
    if (m_mostSeen > 0) {
        auto done = static_cast<float>(m_mostSeen - left) / static_cast<float>(m_mostSeen);
        m_barFill->setContentSize({ std::max(1.f, 220.f * done), 10.f });
    }
}

// 받는 중이면 띄우고, 아니면 아무것도 하지 않는다.
// 에디터 검사에서 계속 부르므로 이미 떠 있는지 확인해야 한다.
void CoopLoadingPopup::refresh() {
    static geode::Ref<CoopLoadingPopup> showing = nullptr;

    if (coop::pendingCount() <= 0) {
        showing = nullptr;
        return;
    }
    if (showing && showing->getParent()) return;

    // 상대가 조금 고친 것까지 창을 띄워 막으면 편집이 자꾸 끊긴다. 레벨을
    // 통째로 받을 때처럼 많이 밀려 있을 때만 띄운다. 시험 플레이 중에는
    // 받은 것을 쌓아만 두므로 띄우지 않는다.
    if (coop::pendingCount() < 50 || !coop::inRoom()) return;
    if (auto editor = LevelEditorLayer::get(); !editor || editor->m_playbackMode != PlaybackMode::Not) return;

    if (auto popup = CoopLoadingPopup::create()) {
        popup->show();
        showing = popup;
    }
}

CoopLoadingPopup* CoopLoadingPopup::create() {
    auto ret = new CoopLoadingPopup();
    if (ret->init()) {
        ret->autorelease();
        return ret;
    }
    delete ret;
    return nullptr;
}

// --- 채팅 창 ---

namespace {
    constexpr float LOG_WIDTH = 286.f;
    constexpr float LOG_HEIGHT = 128.f;
    constexpr float TYPED_WIDTH = 212.f;

    // 기기에 원래 깔린 글꼴. 둘 다 한글이 들어 있다.
    char const* systemFont() {
#ifdef GEODE_IS_WINDOWS
        return "Malgun Gothic";
#else
        return "sans-serif";
#endif
    }

    // 빈 글은 그림을 만들다 실패할 수 있어서 공백 하나로 대신한다.
    char const* orSpace(std::string const& text) {
        return text.empty() ? " " : text.c_str();
    }

    // 글자(바이트가 아니라)가 시작하는 자리들. 한글 한 글자는 3바이트라
    // 바이트로 자르면 반쪽 글자가 생긴다.
    std::vector<std::size_t> letterStarts(std::string const& text) {
        std::vector<std::size_t> starts;
        for (std::size_t i = 0; i < text.size(); ++i) {
            if ((static_cast<unsigned char>(text[i]) & 0xC0) != 0x80) starts.push_back(i);
        }
        return starts;
    }
}

bool CoopChatPopup::init() {
    if (!Popup::init(340.f, 250.f)) return false;

    this->setTitle("Chat", "goldFont.fnt", 0.7f);

    auto panel = darkPanel(310.f, 140.f);
    m_mainLayer->addChildAtPosition(panel, Anchor::Center, ccp(0.f, 12.f));

    // 여러 줄을 한 라벨에 담는다. 긴 말은 알아서 다음 줄로 넘어간다.
    m_log = CCLabelTTF::create(" ", systemFont(), 12.f, CCSize(LOG_WIDTH, 0.f), kCCTextAlignmentLeft);
    m_log->setAnchorPoint({ 0.f, 1.f });
    m_mainLayer->addChildAtPosition(m_log, Anchor::Center, ccp(-LOG_WIDTH / 2.f, 12.f + LOG_HEIGHT / 2.f + 2.f));

    // 글자를 받는 건 Geode 입력칸이 한다. 키보드, 한글 조합, 지우기, 엔터를
    // 다 챙겨준다. 다만 그 칸은 게임 글꼴로 그려서 한글이 안 보이므로, 칸의
    // 글자와 커서는 투명하게 하고 그 위에 우리 라벨을 얹는다.
    m_input = TextInput::create(230.f, "Say something", "chatFont.fnt");
    m_input->setCommonFilter(CommonFilter::None);
    m_input->setMaxCharCount(100);
    m_input->setTextColor({ 255, 255, 255, 0 });
    m_input->setCaretColor({ 0, 0, 0, 0 });
    m_input->setCallback([this](std::string const&) { this->refreshTyped(); });
    m_input->setEnterCallback([this](std::string const&) { this->onSend(); });
    m_input->setFocusCallback([this](TextInput::FocusState state) {
        m_focused = state == TextInput::FocusState::Focused;
        this->refreshTyped();
    });
    m_mainLayer->addChildAtPosition(m_input, Anchor::Bottom, ccp(-36.f, 30.f));

    m_typed = CCLabelTTF::create(" ", systemFont(), 13.f);
    m_typed->setAnchorPoint({ 0.f, 0.5f });
    m_mainLayer->addChildAtPosition(m_typed, Anchor::Bottom, ccp(-36.f - TYPED_WIDTH / 2.f, 30.f));
    m_typed->setZOrder(m_input->getZOrder() + 1);

    auto sendMenu = CCMenu::create();
    sendMenu->setContentSize({ 70.f, 30.f });
    sendMenu->addChild(textButton("Send", "GJ_button_01.png", 0.55f, [this](CCMenuItemSpriteExtra*) {
        this->onSend();
    }));
    sendMenu->setLayout(RowLayout::create());
    m_mainLayer->addChildAtPosition(sendMenu, Anchor::Bottom, ccp(122.f, 30.f));

    coop::setChatOpen(true);
    this->refreshTyped();
    this->tick(0.f);
    this->schedule(schedule_selector(CoopChatPopup::tick), 0.5f);
    return true;
}

void CoopChatPopup::onClose(CCObject* sender) {
    coop::setChatOpen(false);
    Popup::onClose(sender);
}

void CoopChatPopup::tick(float) {
    auto lines = coop::chatLines();

    std::string signature;
    for (auto const& line : lines) signature += line + "\n";
    if (signature == m_shown && !m_shown.empty()) return;
    m_shown = signature;

    if (lines.empty()) {
        m_log->setString("No messages yet");
        m_log->setColor({ 170, 170, 170 });
        return;
    }
    m_log->setColor({ 255, 255, 255 });

    // 판에 다 안 들어가면 오래된 줄부터 뺀다. 줄이 몇 번 꺾일지는 그려봐야 안다.
    for (std::size_t from = 0; from < lines.size(); ++from) {
        std::string text;
        for (auto i = from; i < lines.size(); ++i) {
            if (!text.empty()) text += '\n';
            text += lines[i];
        }
        m_log->setString(text.c_str());
        if (m_log->getContentSize().height <= LOG_HEIGHT) break;
    }
}

void CoopChatPopup::refreshTyped() {
    auto text = std::string(m_input->getString());
    if (m_focused) text += '|';

    m_typed->setString(orSpace(text));
    auto width = m_typed->getContentSize().width;
    if (width <= TYPED_WIDTH || text.empty()) return;

    // 칸보다 길면 끝부분만 보인다. 지금 치는 곳이 늘 보이도록.
    // 한 글자씩 빼며 다시 그리면 느리니, 비율로 어림잡아 자르고 몇 번만 다듬는다.
    auto starts = letterStarts(text);
    auto keep = static_cast<std::size_t>(starts.size() * (TYPED_WIDTH / width) * 0.95f);
    for (int round = 0; round < 6 && keep > 0; ++round) {
        keep = std::min(keep, starts.size());
        auto tail = text.substr(starts[starts.size() - keep]);
        m_typed->setString(tail.c_str());
        if (m_typed->getContentSize().width <= TYPED_WIDTH) return;
        keep = keep * 9 / 10;
    }
}

void CoopChatPopup::onSend() {
    auto text = std::string(m_input->getString());
    if (text.empty()) return;

    coop::sendChat(text);
    m_input->setString("");
    this->refreshTyped();
}

CoopChatPopup* CoopChatPopup::create() {
    auto ret = new CoopChatPopup();
    if (ret->init()) {
        ret->autorelease();
        return ret;
    }
    delete ret;
    return nullptr;
}
