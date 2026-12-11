#pragma once

#include <Geode/Geode.hpp>
#include <Geode/ui/Popup.hpp>
#include <Geode/ui/TextInput.hpp>

#include <string>

// 방 창.
//
// 방 밖에 있을 때와 방 안에 있을 때 보여줄 것이 전혀 다르다. 한 화면에 다
// 늘어놓으면 지금 무엇을 할 수 있는지가 안 보인다. 그래서 두 화면을 두고
// 지금 상태에 맞는 쪽만 띄운다.
//
// - 방 밖: 방 목록(눌러서 들어가기)과 방 만들기
// - 방 안: 채팅, 상대에게 가기, 다시 받기, 나가기
//
// 숫자로 된 진단 정보는 평소에는 필요 없다. 왼쪽 위 (i) 버튼 안에 넣어둔다.
class CoopPopup : public geode::Popup {
protected:
    cocos2d::CCNode* m_lobby = nullptr;
    cocos2d::CCNode* m_room = nullptr;

    // 방 밖
    cocos2d::CCNode* m_roomList = nullptr;
    cocos2d::CCLabelBMFont* m_listNote = nullptr;
    geode::TextInput* m_nameInput = nullptr;
    geode::TextInput* m_passwordInput = nullptr;
    cocos2d::CCMenu* m_createMenu = nullptr;
    cocos2d::CCLabelBMFont* m_hostHint = nullptr;
    cocos2d::CCLabelBMFont* m_connection = nullptr;
    std::string m_shownRooms;
    bool m_shownCanHost = false;
    bool m_layoutDone = false;

    // 방 안
    cocos2d::CCLabelBMFont* m_roomName = nullptr;
    cocos2d::CCLabelBMFont* m_roomPeople = nullptr;
    CCMenuItemSpriteExtra* m_followButton = nullptr;

    bool init();
    void tick(float);
    void buildLobby();
    void buildRoom();
    void rebuildRoomList();
    void layoutLobby(bool canHost);
    void useTypedPassword();

    void onCreate();
    void askJoin(std::string const& name, bool locked);

public:
    static CoopPopup* create();
};

// 버전, 서버, 진단 숫자, 업데이트. 문제가 생겼을 때만 볼 것들.
class CoopInfoPopup : public geode::Popup {
protected:
    cocos2d::CCLabelBMFont* m_versionLabel = nullptr;
    cocos2d::CCLabelBMFont* m_myStatsLabel = nullptr;
    cocos2d::CCLabelBMFont* m_peerStatsLabel = nullptr;
    CCMenuItemSpriteExtra* m_updateButton = nullptr;
    CCMenuItemSpriteExtra* m_soloButton = nullptr;

    bool init();
    void tick(float);

public:
    static CoopInfoPopup* create();
};

// 방에서 레벨을 받는 동안 띄우는 창.
//
// 오브젝트가 많은 레벨은 다 받는 데 시간이 걸린다. 그동안 아무것도
// 안 보여주면 멈춘 것처럼 보이고, 편집을 시작해버리면 받는 중인 것과
// 뒤섞인다. 다 받을 때까지 막아두는 편이 낫다.
class CoopLoadingPopup : public geode::Popup {
protected:
    cocos2d::CCLabelBMFont* m_countLabel = nullptr;
    cocos2d::CCLayerColor* m_barFill = nullptr;
    int m_mostSeen = 0;

    bool init();
    void tick(float);

public:
    static CoopLoadingPopup* create();
    // 지금 받는 중이면 띄우고, 다 받았으면 닫는다.
    static void refresh();
};

// 방 안에서 짧게 주고받는 말.
class CoopChatPopup : public geode::Popup {
protected:
    geode::TextInput* m_input = nullptr;
    cocos2d::CCLabelBMFont* m_lines[8] = {};
    std::string m_shown;

    bool init();
    void tick(float);
    void onSend();

public:
    void onClose(cocos2d::CCObject*) override;
    static CoopChatPopup* create();
};
