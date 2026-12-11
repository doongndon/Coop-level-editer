#include "Coop.hpp"

#include <chrono>
#include <string>
#include <unordered_map>
#include <vector>

using namespace geode::prelude;

// 상대가 지금 어디를 만지고 있는지, 무엇을 잡고 있는지 화면에 보여준다.
//
// 커서는 레벨 좌표로 주고받는다. 사람마다 화면 크기와 확대 배율이 다르기 때문에
// 화면 좌표를 그대로 보내면 엉뚱한 곳에 찍힌다. 레벨 안의 자리로 말해야
// 서로 같은 곳을 가리킬 수 있다.
//
// 그리는 판은 레벨의 오브젝트 판 안에 넣지 않는다.
//
// 예전에는 오브젝트 판에 직접 붙였다. 그러면 레벨과 같이 움직여서 편했지만,
// 그 판은 게임과 다른 에디터 모드들이 "여기 있는 건 전부 오브젝트"라고 믿고
// 훑는 곳이다. 오브젝트가 아닌 것이 섞여 있으면, 그걸 오브젝트처럼 다루다가
// 엉뚱한 곳으로 뛰어 게임이 죽는다. 남의 서랍에 내 물건을 넣어두면 그 서랍
// 주인이 내 물건을 자기 것인 줄 알고 쓰다 다치는 셈이다.
//
// 그래서 에디터 위에 우리만 쓰는 투명한 판을 따로 하나 깔고, 매 프레임 레벨
// 좌표를 화면 좌표로 바꿔 그 위에 그린다.
namespace {
    struct PeerCursor {
        Ref<CCNode> node;
        CCPoint levelPos;
        std::chrono::steady_clock::time_point lastSeen;
    };

    std::unordered_map<std::string, PeerCursor> g_cursors;
    std::chrono::steady_clock::time_point g_lastSent;

    // 보낸 개수와 받은 개수. 어느 쪽이 끊겼는지 창에서 바로 보려고 센다.
    int g_sentCount = 0;
    int g_gotCount = 0;

    // 손가락은 계속 움직이므로 그대로 다 보내면 회선이 낭비된다.
    constexpr auto SEND_INTERVAL = std::chrono::milliseconds(100);
    // 한동안 소식이 없는 커서는 치운다. 상대가 손을 뗐거나 나간 것.
    constexpr auto CURSOR_LIFETIME = std::chrono::seconds(3);
    // 상대가 한꺼번에 아주 많이 잡으면 테두리를 다 그리느라 느려진다.
    constexpr std::size_t MAX_OUTLINES = 300;

    // 상대가 잡고 있는 물체들의 uid.
    std::vector<std::string> g_peerSelection;

    // 상대가 보고 있는 화면. 따라가기 버튼이 쓴다.
    // 화면 한가운데에 있는 레벨 좌표와 확대 배율이다.
    CCPoint g_peerCenter = { 0.f, 0.f };
    bool g_peerHasCenter = false;
    CCPoint g_peerLayerPos = { 0.f, 0.f };
    float g_peerZoom = 0.f;

    std::chrono::steady_clock::time_point g_lastView;
    constexpr auto VIEW_INTERVAL = std::chrono::milliseconds(1000);

    bool cursorsShown() {
        return Mod::get()->getSettingValue<bool>("show-cursors");
    }

    // 사람마다 다른 색을 준다. 누가 누군지 구분되도록.
    ccColor3B colorFor(std::string const& id) {
        static ccColor3B const palette[] = {
            { 110, 200, 255 }, { 255, 170, 90 }, { 160, 255, 130 },
            { 255, 130, 200 }, { 220, 160, 255 }, { 255, 230, 110 },
        };
        std::size_t sum = 0;
        for (auto ch : id) sum += static_cast<unsigned char>(ch);
        return palette[sum % (sizeof(palette) / sizeof(palette[0]))];
    }

    CCNode* buildCursor(std::string const& name, ccColor3B color) {
        auto holder = CCNode::create();

        // 게임 그림을 빌려 쓰지 않고 직접 그린다. 게임 그림은 특정 그림 묶음이
        // 메모리에 있을 때만 찾을 수 있어서, 없으면 아무것도 안 나온다.
        auto dot = CCDrawNode::create();
        auto fill = ccColor4F{ color.r / 255.f, color.g / 255.f, color.b / 255.f, 0.9f };
        dot->drawDot({ 0.f, 0.f }, 6.f, ccColor4F{ 0.f, 0.f, 0.f, 0.55f });
        dot->drawDot({ 0.f, 0.f }, 5.f, fill);
        dot->drawDot({ 0.f, 0.f }, 2.f, ccColor4F{ 1.f, 1.f, 1.f, 0.95f });
        holder->addChild(dot);

        // 글꼴에 없는 글자가 섞이면 글자를 아예 못 만든다. 그릴 수 있는 것만 남긴다.
        std::string plain;
        for (auto ch : name) {
            auto code = static_cast<unsigned char>(ch);
            if (code >= 0x20 && code < 0x7f) plain.push_back(ch);
        }
        if (plain.empty()) plain = "?";

        if (auto label = CCLabelBMFont::create(plain.c_str(), "chatFont.fnt")) {
            label->setScale(0.45f);
            label->setColor(color);
            label->setAnchorPoint({ 0.f, 0.5f });
            label->setPosition({ 8.f, 8.f });
            holder->addChild(label);
        }

        return holder;
    }

    // 에디터 위에 까는 우리 판.
    class CoopOverlay : public CCNode {
    public:
        Ref<CCDrawNode> m_outlines;

        static CoopOverlay* create() {
            auto ret = new CoopOverlay();
            if (ret->init()) {
                ret->autorelease();
                return ret;
            }
            delete ret;
            return nullptr;
        }

        bool init() override {
            if (!CCNode::init()) return false;
            auto outlines = CCDrawNode::create();
            this->addChild(outlines);
            m_outlines = outlines;
            this->scheduleUpdate();
            return true;
        }

        void update(float) override;
    };

    Ref<CoopOverlay> g_overlay;

    // 레벨 좌표를 우리 판 위의 좌표로 바꾼다.
    CCPoint toOverlay(CCNode* overlay, CCNode* from, CCPoint point) {
        return overlay->convertToNodeSpace(from->convertToWorldSpace(point));
    }

    // 지금 에디터에 붙어 있는 우리 판. 없으면 만든다.
    CoopOverlay* overlayFor(LevelEditorLayer* editor) {
        if (!editor) return nullptr;
        if (auto existing = g_overlay.data(); existing && existing->getParent() == editor) {
            return existing;
        }

        auto overlay = CoopOverlay::create();
        if (!overlay) return nullptr;

        // 에디터 버튼들보다는 아래, 레벨보다는 위. 버튼 판의 층을 모르면 맨 위에
        // 둔다. 커서가 버튼 위에 살짝 걸리는 편이 레벨 뒤로 숨는 것보다 낫다.
        int z = 9999;
        if (auto ui = editor->m_editorUI; ui && ui->getZOrder() > 1) z = ui->getZOrder() - 1;
        editor->addChild(overlay, z);
        g_overlay = overlay;
        return overlay;
    }

    void CoopOverlay::update(float) {
        auto editor = LevelEditorLayer::get();
        auto layer = editor ? editor->m_objectLayer : nullptr;
        auto shown = layer && editor == this->getParent() && coop::inRoom() && cursorsShown();
        this->setVisible(shown);
        if (!shown) return;

        for (auto& [id, cursor] : g_cursors) {
            if (auto node = cursor.node.data()) {
                node->setPosition(toOverlay(this, layer, cursor.levelPos));
            }
        }

        auto draw = m_outlines.data();
        if (!draw) return;
        draw->clear();

        auto line = ccColor4F{ 1.f, 0.75f, 0.3f, 0.95f };
        std::size_t drawn = 0;
        for (auto const& uid : g_peerSelection) {
            if (drawn >= MAX_OUTLINES) break;
            auto object = coop::objectForUid(uid);
            if (!object) continue;

            // 화면 밖으로 나간 물체는 게임이 잠시 떼어놓는다. 그런 건 안 보이니 건너뛴다.
            auto parent = object->getParent();
            if (!parent) continue;

            auto box = object->boundingBox();
            CCPoint corners[4] = {
                toOverlay(this, parent, { box.getMinX(), box.getMinY() }),
                toOverlay(this, parent, { box.getMaxX(), box.getMinY() }),
                toOverlay(this, parent, { box.getMaxX(), box.getMaxY() }),
                toOverlay(this, parent, { box.getMinX(), box.getMaxY() }),
            };
            // 속을 채우지 않고 테두리만. 그 물체 자체는 가리지 않아야 한다.
            draw->drawPolygon(corners, 4, ccColor4F{ 0.f, 0.f, 0.f, 0.f }, 1.2f, line);
            ++drawn;
        }
    }
}

namespace coop {

    void applyPeerSelection(std::string const& uids) {
        g_peerSelection.clear();

        size_t start = 0;
        while (start < uids.size()) {
            auto comma = uids.find(',', start);
            auto piece = uids.substr(start, comma == std::string::npos ? std::string::npos : comma - start);
            if (!piece.empty()) g_peerSelection.push_back(std::move(piece));
            if (comma == std::string::npos) break;
            start = comma + 1;
        }
    }

    // 판이 붙어 있는지만 챙긴다. 실제 그리기는 판이 매 프레임 알아서 한다.
    void drawPeerSelection() {
        if (!inRoom()) return;
        overlayFor(LevelEditorLayer::get());
    }

    void sendView() {
        auto editor = LevelEditorLayer::get();
        if (!inRoom() || !editor || !editor->m_objectLayer) return;

        // 화면은 계속 움직인다. 매번 보내면 회선이 낭비되므로 가끔만.
        auto now = std::chrono::steady_clock::now();
        if (now - g_lastView < VIEW_INTERVAL) return;
        g_lastView = now;

        auto layer = editor->m_objectLayer;
        auto size = CCDirector::get()->getWinSize();
        // 화면 한가운데가 레벨의 어디인지. 화면 크기가 달라도 같은 곳을 보려면
        // 판의 위치가 아니라 이 값을 주고받아야 한다. 폰과 컴퓨터는 화면 크기가
        // 달라서, 판의 위치를 그대로 옮기면 한쪽으로 쏠려 보인다.
        auto center = layer->convertToNodeSpace(CCPoint(size.width / 2.f, size.height / 2.f));

        matjson::Value msg;
        msg["type"] = "view";
        msg["x"] = layer->getPositionX();
        msg["y"] = layer->getPositionY();
        msg["z"] = layer->getScale();
        msg["cx"] = center.x;
        msg["cy"] = center.y;
        send(std::move(msg));
    }

    void applyPeerView(float x, float y, float zoom, bool hasCenter, float cx, float cy) {
        g_peerLayerPos = CCPoint(x, y);
        g_peerZoom = zoom;
        g_peerHasCenter = hasCenter;
        g_peerCenter = CCPoint(cx, cy);
    }

    bool hasPeerView() {
        return g_peerZoom > 0.f;
    }

    // 상대가 보고 있는 자리로 화면을 옮긴다.
    void goToPeerView() {
        auto editor = LevelEditorLayer::get();
        if (!editor || !editor->m_objectLayer || !hasPeerView()) return;

        auto layer = editor->m_objectLayer;
        layer->setScale(g_peerZoom);

        // 옛 판은 가운데 좌표를 안 보낸다. 그때는 예전처럼 판 위치를 그대로 쓴다.
        if (!g_peerHasCenter) {
            layer->setPosition(g_peerLayerPos);
            return;
        }

        // 상대 화면 가운데에 있던 레벨 좌표를 내 화면 가운데로 가져온다.
        auto size = CCDirector::get()->getWinSize();
        auto target = CCPoint(size.width / 2.f, size.height / 2.f);
        auto now = layer->convertToWorldSpace(g_peerCenter);
        if (auto parent = layer->getParent()) {
            target = parent->convertToNodeSpace(target);
            now = parent->convertToNodeSpace(now);
        }
        layer->setPosition(layer->getPosition() + (target - now));
    }

    void sendCursor(CCPoint position) {
        if (!inRoom()) return;
        if (!cursorsShown()) return;

        auto now = std::chrono::steady_clock::now();
        if (now - g_lastSent < SEND_INTERVAL) return;
        g_lastSent = now;

        matjson::Value msg;
        msg["type"] = "cursor";
        msg["x"] = position.x;
        msg["y"] = position.y;
        send(std::move(msg));
        ++g_sentCount;
    }

    int cursorsSent() { return g_sentCount; }
    int cursorsReceived() { return g_gotCount; }

    void applyCursor(std::string const& id, std::string const& name, CCPoint position) {
        // 세는 것을 맨 먼저 한다. 아래에서 걸러져도 "서버에서 오긴 왔다"는
        // 사실은 남아야, 안 보이는 원인이 전달 문제인지 그리기 문제인지 갈린다.
        ++g_gotCount;

        if (!cursorsShown()) return;

        auto overlay = overlayFor(LevelEditorLayer::get());
        if (!overlay) return;

        auto found = g_cursors.find(id);
        if (found == g_cursors.end() || !found->second.node || found->second.node->getParent() != overlay) {
            if (found != g_cursors.end()) {
                if (auto old = found->second.node.data()) old->removeFromParent();
                g_cursors.erase(found);
            }
            auto node = buildCursor(name.empty() ? "?" : name, colorFor(id));
            overlay->addChild(node);
            found = g_cursors.emplace(id, PeerCursor{ node, position, {} }).first;
        }

        found->second.levelPos = position;
        found->second.lastSeen = std::chrono::steady_clock::now();
    }

    void removeCursor(std::string const& id) {
        auto found = g_cursors.find(id);
        if (found == g_cursors.end()) return;

        if (auto node = found->second.node.data()) {
            node->removeFromParent();
        }
        g_cursors.erase(found);
    }

    void clearCursors() {
        g_peerSelection.clear();
        g_peerZoom = 0.f;
        g_peerHasCenter = false;

        for (auto& [id, cursor] : g_cursors) {
            if (auto node = cursor.node.data()) {
                node->removeFromParent();
            }
        }
        g_cursors.clear();

        if (auto overlay = g_overlay.data()) {
            overlay->removeFromParent();
        }
        g_overlay = nullptr;
    }

    void fadeOldCursors() {
        auto now = std::chrono::steady_clock::now();
        for (auto it = g_cursors.begin(); it != g_cursors.end();) {
            if (now - it->second.lastSeen > CURSOR_LIFETIME) {
                if (auto node = it->second.node.data()) {
                    node->removeFromParent();
                }
                it = g_cursors.erase(it);
            } else {
                ++it;
            }
        }
    }

}
