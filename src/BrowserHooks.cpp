#include "Coop.hpp"
#include "CoopPopup.hpp"

#include <Geode/modify/LevelBrowserLayer.hpp>
#include <Geode/ui/BasedButtonSprite.hpp>

using namespace geode::prelude;

// 내 레벨 목록에 COOP 버튼을 붙인다. 남의 방에는 여기서 들어간다.
//
// 에디터 한복판에서 화면을 갈아치우면 다른 에디터 모드들이 발밑을 잃는다.
// 레벨 목록에서 들어가면 GD가 원래 레벨을 여는 방식과 같아진다.
//
// 버튼은 왼쪽 아래 작은 버튼 줄(가져오기, 백업이 있는 곳)에 끼워 넣는다.
// 그 줄은 들어온 버튼을 알아서 세워서 다른 모드 버튼과 겹치지 않는다.
class $modify(CoopLevelBrowser, LevelBrowserLayer) {
    bool init(GJSearchObject* object) {
        if (!LevelBrowserLayer::init(object)) return false;

        // 남은 임시 레벨을 여기서도 치운다. 사람들이 "남았다"고 보는 자리가 여기다.
        coop::sweepOldWorkspaces();

        // 에디터에서 방에 들어가느라 여기를 거쳐 가는 중이면, 목록이 화면에
        // 올라온 다음에 에디터를 연다. 여기서 바로 열면 아직 옛 에디터가 살아 있다.
        if (coop::hasPendingWorkspace()) {
            this->scheduleOnce(schedule_selector(CoopLevelBrowser::coopOpenPending), 0.05f);
        }

        if (!object || object->m_searchType != SearchType::MyLevels) return true;

        auto sprite = CircleButtonSprite::createWithSprite(
            "coop-icon.png"_spr, 1.f, CircleBaseColor::Green, CircleBaseSize::Small
        );
        CCNode* top = sprite;
        if (!top) top = ButtonSprite::create("COOP", "bigFont.fnt", "GJ_button_01.png", 0.5f);

        auto button = CCMenuItemExt::createSpriteExtra(top, [](CCMenuItemSpriteExtra*) {
            if (auto popup = CoopPopup::create()) popup->show();
        });
        button->setID("coop-button"_spr);

        if (auto menu = this->getChildByID("bottom-left-menu")) {
            // 다른 버튼들과 크기를 맞춘다. 이 줄의 버튼들은 꽤 작다.
            if (auto first = menu->getChildByIndex(0)) {
                auto want = first->getScaledContentSize().height;
                auto have = button->getContentSize().height;
                if (want > 0.f && have > 0.f) button->setScale(want / have);
            }
            menu->addChild(button);
            menu->updateLayout();
            return true;
        }

        // Node IDs가 없으면 그 줄을 못 찾는다. 왼쪽 빈 곳에 따로 둔다.
        auto size = CCDirector::get()->getWinSize();
        auto menu = CCMenu::create();
        menu->setID("coop-menu"_spr);
        menu->setContentSize(button->getScaledContentSize());
        menu->setPosition({ size.width * 0.148f, size.height * 0.636f });
        menu->addChild(button);
        button->setPosition({ menu->getContentWidth() / 2.f, menu->getContentHeight() / 2.f });
        this->addChild(menu, 50);
        return true;
    }

    void coopOpenPending(float) {
        coop::openPendingWorkspace();
    }
};
