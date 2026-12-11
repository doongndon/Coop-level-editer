#include "Coop.hpp"
#include "CoopPopup.hpp"

#include <Geode/modify/EditorUI.hpp>
#include <Geode/ui/BasedButtonSprite.hpp>
#include <Geode/ui/Notification.hpp>

#include <algorithm>

using namespace geode::prelude;

// 에디터에 COOP 버튼 하나를 둔다.
//
// 예전에는 글자로 된 줄을 화면 위에 띄우고 손잡이로 끌어 옮기게 했다. 화면마다
// 비어 있는 자리가 달라서였는데, 그러다 보니 다른 모드 버튼과 겹치고, 줄을
// 끌려고 화면 터치를 가로채야 했다.
//
// 이제는 다른 모드들처럼 GD 오른쪽 위 버튼 줄(일시정지, 설정이 있는 곳)에
// 들어간다. 그 줄은 들어온 버튼들을 알아서 나란히 세워서, 다른 모드가 버튼을
// 넣어도 서로 겹치지 않는다. 한 줄로 선 손님들 사이에 끼어 서는 셈이다.
//
// GD 기본 글꼴에는 한글 글리프가 없어서 화면에 쓰는 글은 영문으로만 쓴다.
namespace {
    // 버튼에 얹는 작은 표시들. 상태 점과 안 읽은 채팅 수.
    struct Badges {
        CCDrawNode* dot = nullptr;
        CCDrawNode* chat = nullptr;
        CCLabelBMFont* chatCount = nullptr;
    };

    // 테두리 있는 동그라미. 게임 그림을 빌리지 않고 직접 그린다.
    // 그림은 특정 묶음이 올라와 있을 때만 찾을 수 있어서, 없으면 아무것도 안 나온다.
    void paintCircle(CCDrawNode* node, float radius, ccColor3B color) {
        if (!node) return;
        node->clear();
        node->drawDot({ 0.f, 0.f }, radius + 1.2f, ccColor4F{ 0.f, 0.f, 0.f, 0.85f });
        node->drawDot({ 0.f, 0.f }, radius, ccColor4F{ color.r / 255.f, color.g / 255.f, color.b / 255.f, 1.f });
    }
}

class $modify(CoopEditorUI, EditorUI) {
    struct Fields {
        CCMenuItemSpriteExtra* m_button = nullptr;
        Badges m_badges;
        int m_shownUnread = -1;
        int m_shownState = -1;

        // 에디터가 닫힌다. 방에서도 나간다.
        //
        // 그대로 두면 방장이 메뉴로 나가도 방에는 남아 있는 것으로 보여서,
        // 상대는 방장이 있는 줄 알고 혼자 계속 만든다. 나가는 길(저장하고
        // 나가기, 그냥 나가기, 저장하고 플레이 등)이 여럿이라 하나하나 잡지
        // 않고 에디터가 사라지는 순간 한 번에 잡는다.
        //
        // 방에 들어가느라 임시 레벨로 옮겨 가는 중이면 나가면 안 된다.
        ~Fields() {
            if (coop::inRoom() && !coop::isOpeningWorkspace()) coop::leaveRoom();
        }
    };

    // 우리 버튼의 그림. 테두리 동그라미 위에 커서 두 개.
    CCNode* coopButtonSprite() {
        auto sprite = CircleButtonSprite::createWithSprite(
            "coop-icon.png"_spr, 1.f, CircleBaseColor::Green, CircleBaseSize::Small
        );
        if (sprite) return sprite;
        // 그림을 못 찾으면 글자로라도 띄운다. 버튼이 아예 없으면 방에 못 들어간다.
        return ButtonSprite::create("COOP", "bigFont.fnt", "GJ_button_01.png", 0.6f);
    }

    void addCoopButton() {
        auto button = CCMenuItemExt::createSpriteExtra(this->coopButtonSprite(), [](CCMenuItemSpriteExtra*) {
            if (auto popup = CoopPopup::create()) popup->show();
        });
        button->setID("coop-button"_spr);
        m_fields->m_button = button;

        // 상태 점. 오른쪽 아래.
        auto size = button->getContentSize();
        auto dot = CCDrawNode::create();
        dot->setPosition({ size.width - 4.f, 5.f });
        paintCircle(dot, 3.8f, { 150, 150, 150 });
        button->addChild(dot, 5);
        m_fields->m_badges.dot = dot;

        // 안 읽은 채팅. 오른쪽 위.
        auto chat = CCDrawNode::create();
        chat->setPosition({ size.width - 3.f, size.height - 3.f });
        paintCircle(chat, 6.f, { 235, 60, 60 });
        chat->setVisible(false);
        button->addChild(chat, 6);
        m_fields->m_badges.chat = chat;

        auto count = CCLabelBMFont::create("0", "bigFont.fnt");
        count->setScale(0.28f);
        count->setPosition(chat->getPosition());
        count->setVisible(false);
        button->addChild(count, 7);
        m_fields->m_badges.chatCount = count;

        // 오른쪽 위 버튼 줄에 끼워 넣는다. 그 줄은 Node IDs 모드가 이름을 붙여준다.
        if (auto menu = this->getChildByID("settings-menu")) {
            menu->addChild(button);
            menu->updateLayout();
            return;
        }

        // Node IDs가 없으면 줄을 못 찾는다. 그때는 우리 메뉴를 그 자리 아래에 둔다.
        auto winSize = CCDirector::get()->getWinSize();
        auto menu = CCMenu::create();
        menu->setID("coop-menu"_spr);
        menu->setContentSize(button->getScaledContentSize());
        menu->setPosition({ winSize.width - 22.f, winSize.height - 62.f });
        menu->addChild(button);
        button->setPosition({ menu->getContentWidth() / 2.f, menu->getContentHeight() / 2.f });
        this->addChild(menu, 10);
    }

    bool init(LevelEditorLayer* editorLayer) {
        if (!EditorUI::init(editorLayer)) return false;

        this->addCoopButton();

        coop::clearCursors();

        // 파일만 새것이고 도는 코드가 옛것이면, 무엇을 고쳐도 반영되지 않는다.
        if (coop::binaryIsStale()) {
            Notification::create(
                fmt::format("Coop: restart GD to finish updating ({})", coop::builtVersion()),
                NotificationIcon::Warning, 6.f
            )->show();
        }

        if (coop::consumeWorkspaceEntry()) {
            // 방에 들어가느라 우리가 직접 연 에디터다. 빈 레벨에서 방 내용을 받는다.
            coop::enterEditor();
            coop::clearLevel();
        } else {
            // 평소에 에디터에 들어올 때는 항상 방 밖에서 시작한다.
            //
            // 레벨을 열자마자 저절로 방에 들어가면, 화면이 그 방의 레벨로 넘어가
            // 방금 연 레벨을 눈앞에서 놓치게 된다. 방은 사용자가 직접 고르게 한다.
            if (coop::inRoom()) coop::leaveRoom();
            coop::enterEditor();
        }

        // 설정에서 꺼두지 않았으면 서버에는 알아서 접속한다. 방에는 안 들어간다.
        if (Mod::get()->getSettingValue<bool>("auto-join")
            && coop::state() == coop::State::Disconnected) {
            coop::connect();
        }

        this->refreshCoopButton();
        this->schedule(schedule_selector(CoopEditorUI::coopTick), 0.25f);
        return true;
    }

    // 버튼에 얹은 점과 숫자를 지금 상태에 맞춘다.
    void refreshCoopButton() {
        auto& badges = m_fields->m_badges;

        // 0 끊김, 1 접속만, 2 방에 혼자 또는 받는 중, 3 상대와 함께
        int state = 0;
        if (coop::state() == coop::State::Connected) {
            state = 1;
            if (coop::inRoom()) state = (coop::peerCount() > 0 && coop::pendingCount() == 0) ? 3 : 2;
        } else if (coop::state() == coop::State::Connecting) {
            state = 1;
        }

        if (state != m_fields->m_shownState) {
            m_fields->m_shownState = state;
            static ccColor3B const colors[] = {
                { 235, 70, 70 }, { 150, 150, 150 }, { 255, 200, 60 }, { 80, 230, 90 },
            };
            paintCircle(badges.dot, 3.8f, colors[state]);
        }

        auto unread = coop::unreadChat();
        if (unread != m_fields->m_shownUnread) {
            m_fields->m_shownUnread = unread;
            auto show = unread > 0;
            if (badges.chat) badges.chat->setVisible(show);
            if (badges.chatCount) {
                badges.chatCount->setVisible(show);
                badges.chatCount->setString(unread > 9 ? "9+" : fmt::format("{}", unread).c_str());
            }
        }
    }

    void coopTick(float) {
        // 선택 중인 것부터 본다. 편집 중인 오브젝트라 가장 먼저 전해져야 한다.
        coop::syncSelection(this->getSelectedObjects());
        // 그다음 레벨 전체를 조금씩 나눠 훑는다. 되돌리기처럼 어떤 경로로 바뀌었든
        // 결과적으로 달라진 것이 있으면 여기서 잡힌다.
        coop::reconcile();
        // 방에 들어가느라 에디터가 열리기 전에 온 설정이 있으면 지금 반영한다.
        coop::flushPendingSettings();
        coop::tickSongDownload();
        coop::fadeOldCursors();
        coop::drawPeerSelection();
        CoopLoadingPopup::refresh();
        coop::sendView();
        this->refreshCoopButton();
    }

    // 손가락이 닿고, 움직이고, 떨어질 때 자리를 상대에게 알린다.
    //
    // 이 셋은 보기만 한다. 게임에 먼저 넘기고, 막거나 바꾸지 않는다. 터치를
    // 가로채면 같은 곳을 보는 다른 에디터 모드들이 손짓을 못 받는다.
    //
    // 화면 좌표가 아니라 레벨 좌표로 바꿔서 보내야 서로 같은 곳을 가리킨다.
    void tellWhereIAm(CCTouch* touch) {
        if (auto editor = LevelEditorLayer::get(); editor && editor->m_objectLayer && touch) {
            coop::sendCursor(editor->m_objectLayer->convertToNodeSpace(touch->getLocation()));
        }
    }

    bool ccTouchBegan(CCTouch* touch, CCEvent* event) {
        auto handled = EditorUI::ccTouchBegan(touch, event);
        this->tellWhereIAm(touch);
        return handled;
    }

    void ccTouchMoved(CCTouch* touch, CCEvent* event) {
        EditorUI::ccTouchMoved(touch, event);
        this->tellWhereIAm(touch);
    }

    void ccTouchEnded(CCTouch* touch, CCEvent* event) {
        EditorUI::ccTouchEnded(touch, event);
        this->tellWhereIAm(touch);
    }

    // 사람이 오브젝트를 옮겼다. 게임이 직접 알려주는 순간이다.
    void moveObject(GameObject* object, cocos2d::CCPoint offset) {
        EditorUI::moveObject(object, offset);
        coop::noticeLocalEdit(object);
    }

    // 돌리기, 크기, 뒤집기 같은 것도 마찬가지다.
    void transformObject(GameObject* object, EditCommand command, bool snap) {
        EditorUI::transformObject(object, command, snap);
        coop::noticeLocalEdit(object);
    }

    GameObject* createObject(int objectID, CCPoint position) {
        auto object = EditorUI::createObject(objectID, position);
        coop::noticeObject(object);
        return object;
    }

    CCArray* pasteObjects(std::string str, bool withColor, bool noUndo) {
        auto created = EditorUI::pasteObjects(std::move(str), withColor, noUndo);

        if (created) {
            for (unsigned int i = 0; i < created->count(); ++i) {
                coop::noticeObject(static_cast<GameObject*>(created->objectAtIndex(i)));
            }
        }
        return created;
    }
};
