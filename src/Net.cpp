#include "Coop.hpp"

#include <ixwebsocket/IXWebSocket.h>

#include <Geode/ui/Notification.hpp>
#include <Geode/utils/file.hpp>

#include <asp/fs.hpp>

#include <atomic>
#include <cctype>
#include <utility>
#include <mutex>
#include <string>
#include <vector>

using namespace geode::prelude;

namespace {
    ix::WebSocket g_socket;
    std::atomic<coop::State> g_state = coop::State::Disconnected;
    std::atomic<int> g_peerCount = 0;

    // 접속이 왜 실패했는지. 소켓 스레드가 쓰고 화면 쪽에서 읽는다.
    // 이게 없으면 서버가 꺼졌든 주소가 틀렸든 전부 "연결 중"으로만 보여서
    // 무엇을 고쳐야 할지 알 수가 없다.
    std::mutex g_errorMutex;
    std::string g_lastError;

    // 서버가 알려준 방 목록. 메인 스레드에서만 쓴다.
    std::vector<coop::RoomEntry> g_roomList;

    // 서버가 "너는 이 방에 있다"고 확인해준 이름. 내가 원하는 방이 아니라
    // 실제로 들어간 방만 여기 들어간다. 이 둘을 섞어 쓴 것이 지난번 혼선의 원인이었다.
    std::string g_currentRoom;

    // 서버가 알려준 자기 버전. 배포가 갱신됐는지 창에서 바로 보려고 받아둔다.
    std::string g_serverVersion;

    // 상대가 알려준 자기 상태. 두 기기를 오가지 않고 한 화면에서 보려는 것.
    std::string g_peerStats;

    // 혼자 시험하기. 서버가 내가 보낸 것을 가짜 상대 이름으로 돌려준다.
    // 소켓 실톳에서도 읽으므로 atomic으로 둔다.
    std::atomic<bool> g_solo = false;

    // 아직 접속 전에 "방 만들기"를 누른 경우. 연결되면 들어가기 대신 만들기를 보낸다.
    std::atomic<bool> g_createOnConnect = false;

    void setLastError(std::string reason) {
        std::lock_guard lock(g_errorMutex);
        g_lastError = std::move(reason);
    }

    std::string settingString(char const* key) {
        return Mod::get()->getSettingValue<std::string>(key);
    }

    bool isPlainAscii(std::string const& text) {
        for (auto ch : text) {
            if (static_cast<unsigned char>(ch) >= 0x80) return false;
        }
        return true;
    }

    // 암호화 연결에 쓸 인증서 묶음의 자리.
    //
    // IXWebSocket v11.4.6은 묶음을 파일로만 받는다. 그런데 그 파일을 여는 쪽이
    // 윈도우에서 한글 같은 글자가 섞인 경로를 못 연다. 사용자 이름이 한글이면
    // 저장 폴더 경로에 한글이 들어가서 "인증서를 못 읽었다"며 접속이 안 된다.
    //
    // 그래서 경로가 영문으로만 된 자리를 찾아 쓴다. 그런 자리가 없으면 윈도우는
    // 운영체제가 들고 있는 인증서를 쓴다. 안드로이드는 그게 안 되지만, 안드로이드
    // 경로에는 한글이 들어갈 일이 없다.
    std::string caBundlePath() {
        asp::fs::Path places[] = {
            Mod::get()->getSaveDir() / "cacert.pem",
            dirs::getModRuntimeDir() / Mod::get()->getID() / "cacert.pem",
        };

        for (auto const& path : places) {
            auto text = path.string();
            if (!isPlainAscii(text)) continue;
            if (asp::fs::exists(path)) return text;
            if (file::writeString(path, coop::caBundlePem())) return text;
        }

#ifdef GEODE_IS_WINDOWS
        // IXWebSocket이 "운영체제 것을 써라"로 알아듣는 값이다.
        return "SYSTEM";
#else
        log::warn("인증서 묶음을 둘 자리를 찾지 못했습니다. 암호화 접속이 실패할 수 있습니다");
        return "";
#endif
    }

    void sendRaw(matjson::Value const& msg) {
        g_socket.send(msg.dump(matjson::NO_INDENTATION));
    }

    void sendHello() {
        matjson::Value msg;
        // 상대 화면에 누구 커서인지 띄우려면 이름이 필요하다.
        msg["type"] = "hello";
        msg["name"] = coop::defaultPlayerName();
        sendRaw(msg);
    }

    // 방을 만들거나 들어갈 때 쓴 열쇠. 연결이 끊겨 다시 들어갈 때도 필요하다.
    std::string g_roomPassword;

    void sendRoomAction(char const* type, std::string const& room) {
        matjson::Value msg;
        msg["type"] = type;
        msg["room"] = room;
        msg["name"] = coop::defaultPlayerName();
        msg["password"] = g_roomPassword;
        sendRaw(msg);
    }

    // 다시 붙었을 때 돌아갈 방. 이번 게임 안에서만 쓰고 저장하지 않는다.
    // 메인 스레드에서만 읽고 쓴다.
    std::string g_pendingRoom;

    // 끊겼다 붙어서 다시 들어가는 중인 방. 서버 답을 받으면 비운다.
    std::string g_rejoinRoom;

    // 방에 있다가 끊겼으면 그 방을 기억해둔다. 방 밖이었으면 아무것도 안 한다.
    void rememberWhereWeWere() {
        Loader::get()->queueInMainThread([]() {
            if (!g_currentRoom.empty()) {
                g_pendingRoom = g_currentRoom;
                g_rejoinRoom = g_currentRoom;
            }
        });
    }

    void onSocketMessage(ix::WebSocketMessagePtr const& msg) {
        switch (msg->type) {
            case ix::WebSocketMessageType::Open: {
                g_state = coop::State::Connected;
                setLastError("");
                sendHello();
                if (g_solo) {
                    matjson::Value solo;
                    solo["type"] = "solo";
                    solo["on"] = true;
                    sendRaw(solo);
                }
                // 연결되면 "가려던 방"이 있을 때만 그리로 간다.
                //
                // 예전에는 저장해둔 방 이름을 보고 무조건 들어갔다. 그런데 이
                // 접속은 게임을 켤 때 로딩 화면에서 일어난다. 손님으로 들어가면
                // 곧바로 에디터를 여는데, 아직 게임이 다 뜨지도 않은 판에
                // 화면을 에디터로 갈아치우니 다른 에디터 모드들이 준비도 안 된
                // 채로 깨어나서 죽었다.
                //
                // 그래서 "가려던 방"은 이번 게임에서 실제로 생긴 것만 담는다.
                // 사용자가 방을 고르거나, 방에 있다가 연결이 끊긴 경우다.
                // 게임을 켜는 것만으로는 아무 데도 안 들어간다.
                Loader::get()->queueInMainThread([]() {
                    if (g_pendingRoom.empty()) return;
                    auto room = g_pendingRoom;
                    g_pendingRoom.clear();
                    sendRoomAction(g_createOnConnect.exchange(false) ? "create" : "join", room);
                });
                return;
            }

            case ix::WebSocketMessageType::Error:
                g_state = coop::State::Connecting;
                g_peerCount = 0;
                setLastError(msg->errorInfo.reason);
                log::warn("접속 실패: {}", msg->errorInfo.reason);
                rememberWhereWeWere();
                return;

            case ix::WebSocketMessageType::Close:
                g_state = coop::State::Connecting;
                g_peerCount = 0;
                // 이 글은 게임 글꼴로 창에 그려진다. 한글은 빈칸으로 나온다.
                setLastError(
                    msg->closeInfo.reason.empty()
                        ? fmt::format("Disconnected ({}) - reconnecting", msg->closeInfo.code)
                        : msg->closeInfo.reason
                );
                rememberWhereWeWere();
                return;

            case ix::WebSocketMessageType::Message:
                break;

            default:
                return;
        }

        auto parsed = matjson::parse(msg->str);
        if (!parsed) {
            log::warn("서버 메시지를 해석하지 못했습니다");
            return;
        }

        // 소켓 콜백은 별도 스레드에서 불린다. 게임 오브젝트를 만지는 일은
        // 반드시 메인 스레드로 넘겨야 한다.
        Loader::get()->queueInMainThread([value = std::move(parsed).unwrap()]() {
            auto type = value["type"].asString().unwrapOr("");

            if (type == "server") {
                g_serverVersion = value["version"].asString().unwrapOr("");
                return;
            }

            if (type == "stats") {
                g_peerStats = fmt::format(
                    "{}: {}",
                    value["name"].asString().unwrapOr("?"),
                    value["text"].asString().unwrapOr("")
                );
                return;
            }

            if (type == "peers") {
                g_peerCount = static_cast<int>(value["count"].asInt().unwrapOr(0));
                return;
            }

            if (type == "rooms") {
                g_roomList.clear();
                auto list = value["list"];
                if (list.isArray()) {
                    for (auto const& entry : list) {
                        coop::RoomEntry room;
                        room.name = entry["name"].asString().unwrapOr("");
                        room.count = static_cast<int>(entry["count"].asInt().unwrapOr(0));
                        room.owner = entry["owner"].asString().unwrapOr("");
                        room.objects = static_cast<int>(entry["objects"].asInt().unwrapOr(0));
                        room.locked = entry["locked"].asInt().unwrapOr(0) != 0;
                        if (!room.name.empty()) g_roomList.push_back(std::move(room));
                    }
                }
                return;
            }

            // 어느 방에 있는지는 서버 말만 믿는다.
            if (type == "room") {
                auto name = value["name"].asString().unwrapOr("");
                auto mode = value["mode"].asString().unwrapOr("");
                auto rejoin = std::exchange(g_rejoinRoom, std::string());

                // 끊긴 사이에 내 방이 사라졌다.
                //
                // 방은 마지막 사람이 나가는 순간 없어진다. 방장 혼자 있다가 폰
                // 화면이 꺼져 잠깐 끊기면 방이 통째로 사라지고, 다시 붙어도 들어갈
                // 방이 없다. 방장의 레벨이 원본이니 같은 이름으로 다시 열면 된다.
                if (name.empty() && !rejoin.empty() && rejoin == g_currentRoom && coop::isHosting()) {
                    sendRoomAction("create", rejoin);
                    return;
                }

                if (name == g_currentRoom) {
                    if (name.empty()) return;
                    // 같은 방에 다시 들어왔다. 대응표는 그대로 쓴다.
                    if (mode == "host" && coop::isHosting()) {
                        // 방이 새로 열렸다. 비어 있으니 내 레벨을 다시 올린다.
                        coop::uploadWholeLevel();
                    } else if (mode == "guest") {
                        // 끊긴 사이에 상대가 지운 것은 곧 올 목록에 없다.
                        coop::beginRoomSnapshot();
                    }
                    return;
                }

                g_currentRoom = name;
                g_peerCount = 0;
                coop::clearCursors();
                coop::clearChat();

                // 방이 바뀌면 이전 방에서 쓰던 대응표는 전부 의미가 없다.
                // 여기서 비우지 않으면 옛 uid가 새 방에 섞여 들어가 꼬인다.
                //
                // 방의 레벨을 다시 달라고는 하지 않는다. 서버가 들어오는 사람에게
                // 이미 보내주고, 손님은 임시 에디터가 열릴 때 한 번 더 받는다.
                coop::resetSync();

                // 한 레벨에서 같이 작업하므로 어느 레벨이 원본인지 정해야 한다.
                // 방이 비어 있으면 내 레벨이 원본이 되고(host),
                // 이미 레벨이 있으면 내 것을 비우고 그것을 받는다(guest).
                std::string note;
                if (mode == "host") {
                    coop::uploadWholeLevel();
                    note = fmt::format("Sharing your level in \"{}\"", name);
                } else if (mode == "guest") {
                    // 손님은 자기 레벨을 건드리지 않는다. 임시 레벨을 새로
                    // 만들어 그리로 옮겨가고, 방 내용은 거기에 받는다.
                    coop::openWorkspace(name);
                    note = fmt::format("Loading the level from \"{}\"", name);
                } else {
                    note = "Left the room";
                }

                if (Mod::get()->getSettingValue<bool>("show-notifications")) {
                    Notification::create(note, NotificationIcon::Success)->show();
                }
                return;
            }

            if (type == "error") {
                auto reason = value["reason"].asString().unwrapOr("Something went wrong");
                setLastError(reason);
                Notification::create(reason, NotificationIcon::Error)->show();
                return;
            }

            if (type == "cursor") {
                coop::applyCursor(
                    value["from"].asString().unwrapOr(""),
                    value["name"].asString().unwrapOr(""),
                    cocos2d::CCPoint(
                        static_cast<float>(value["x"].asDouble().unwrapOr(0)),
                        static_cast<float>(value["y"].asDouble().unwrapOr(0))
                    )
                );
                return;
            }

            if (type == "sel") {
                coop::applyPeerSelection(value["uids"].asString().unwrapOr(""));
                return;
            }

            if (type == "view") {
                coop::applyPeerView(
                    static_cast<float>(value["x"].asDouble().unwrapOr(0)),
                    static_cast<float>(value["y"].asDouble().unwrapOr(0)),
                    static_cast<float>(value["z"].asDouble().unwrapOr(0)),
                    value.contains("cx"),
                    static_cast<float>(value["cx"].asDouble().unwrapOr(0)),
                    static_cast<float>(value["cy"].asDouble().unwrapOr(0))
                );
                return;
            }

            if (type == "chat") {
                coop::addChatLine(
                    value["name"].asString().unwrapOr("?"),
                    value["text"].asString().unwrapOr("")
                );
                return;
            }

            if (type == "left") {
                coop::removeCursor(value["from"].asString().unwrapOr(""));
                return;
            }

            if (type == "joined") {
                if (Mod::get()->getSettingValue<bool>("show-notifications")) {
                    auto who = value["name"].asString().unwrapOr("Someone");
                    Notification::create(
                        fmt::format("{} joined the room", who), NotificationIcon::Info
                    )->show();
                }
                return;
            }

            coop::handleMessage(value);
        });
    }
}

namespace coop {

    void connect() {
        auto url = settingString("server-url");

        g_socket.stop();
        g_peerCount = 0;
        // 서버가 방을 확인해주기 전까지는 방 밖이다.
        g_currentRoom.clear();
        g_serverVersion.clear();
        g_peerStats.clear();

        if (url.empty()) {
            g_state = State::Disconnected;
            return;
        }

        // 앞부분을 빼먹고 주소만 적는 경우가 흔해서 그대로 살려준다.
        // 호스팅은 대부분 암호화 연결이므로 wss:// 로 본다.
        if (url.find("://") == std::string::npos) {
            url = "wss://" + url;
        }

        g_state = State::Connecting;
        g_socket.setUrl(url);

        // 주소가 wss:// 면 IXWebSocket이 알아서 암호화 연결을 쓴다.
        // 다만 신뢰할 인증서는 우리가 알려줘야 한다.
        if (auto caPath = caBundlePath(); !caPath.empty()) {
            ix::SocketTLSOptions tlsOptions;
            tlsOptions.caFile = caPath;
            g_socket.setTLSOptions(tlsOptions);
        }

        g_socket.setOnMessageCallback(&onSocketMessage);
        g_socket.enableAutomaticReconnection();
        g_socket.start();
    }

    State state() {
        return g_state;
    }

    int peerCount() {
        return g_peerCount;
    }

    std::string lastError() {
        std::lock_guard lock(g_errorMutex);
        return g_lastError;
    }

    std::string serverVersion() {
        return g_serverVersion;
    }

    std::string peerStats() {
        return g_peerStats;
    }

    void send(matjson::Value msg) {
        if (g_state != State::Connected) return;
        g_socket.send(msg.dump(matjson::NO_INDENTATION));
    }

    std::string defaultPlayerName() {
        if (auto manager = GameManager::sharedState()) {
            auto name = std::string(manager->m_playerName);
            if (!name.empty()) return name;
        }
        return "Player";
    }

    std::string suggestedRoomName() {
        return defaultPlayerName() + "'s room";
    }

    std::string currentRoom() {
        return g_currentRoom;
    }

    bool inRoom() {
        return g_state == State::Connected && !g_currentRoom.empty();
    }

    // 방 만들기와 들어가기는 접속을 다시 하지 않는다. 예전에는 방을 바꿀 때마다
    // 소켓을 끊고 새로 이었는데, 그 사이에 오간 메시지가 사라져서 꼬였다.
    // 시험용 기능을 볼 사람인지.
    //
    // 혼자 시험하기는 만드는 사람이 확인할 때만 쓰는 것이다. 남들 화면에
    // 띄워두면 무슨 버튼인지 알 수 없고, 잘못 눌러 있지도 않은 상대가
    // 있는 것처럼 보이게 된다.
    bool isTester() {
        auto name = defaultPlayerName();
        std::string lowered;
        for (auto ch : name) {
            lowered += static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        }
        return lowered == "0octagon0";
    }

    void setSoloTest(bool on) {
        g_solo = on;

        matjson::Value msg;
        msg["type"] = "solo";
        msg["on"] = on;
        send(std::move(msg));
    }

    bool soloTest() {
        return g_solo;
    }

    void setRoomPassword(std::string password) {
        g_roomPassword = std::move(password);
    }

    void createRoom(std::string room) {
        g_rejoinRoom.clear();
        if (g_state != State::Connected) {
            g_pendingRoom = room;
            g_createOnConnect = true;
            connect();
            return;
        }
        sendRoomAction("create", room);
    }

    void joinRoom(std::string room) {
        g_rejoinRoom.clear();
        if (g_state != State::Connected) {
            g_pendingRoom = room;
            g_createOnConnect = false;
            connect();
            return;
        }
        sendRoomAction("join", room);
    }

    void leaveRoom() {
        // 나가겠다고 해놓고 다시 붙을 때 도로 들어가면 안 된다.
        g_pendingRoom.clear();
        g_rejoinRoom.clear();
        if (g_state != State::Connected) {
            g_currentRoom.clear();
            return;
        }
        matjson::Value msg;
        msg["type"] = "leave";
        sendRaw(msg);
    }

    void requestRoomList() {
        matjson::Value msg;
        msg["type"] = "rooms";
        send(std::move(msg));
    }

    std::vector<RoomEntry> roomList() {
        return g_roomList;
    }

}
