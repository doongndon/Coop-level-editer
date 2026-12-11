#include "Coop.hpp"

#include <Geode/ui/Notification.hpp>

#include <deque>
#include <string>

using namespace geode::prelude;

// 방 안에서 짧게 주고받는 말. 한글도 된다.
//
// GD 기본 글꼴에는 한글 글자가 없다. 그래서 채팅 글은 게임 글꼴이 아니라
// 폰과 컴퓨터에 원래 깔려 있는 글꼴로 그린다(CoopPopup.cpp). 여기서는 글자를
// 고르지 않고, 깨진 글자와 보이지 않는 제어 문자만 걸러낸다.
namespace {
    std::deque<std::string> g_lines;
    // 줄바꿈 때문에 한 화면에 다 안 들어갈 수 있다. 창이 넘치는 만큼은 위에서 자른다.
    constexpr std::size_t KEEP = 12;
    constexpr std::size_t MAX_CHARS = 100;

    // 창을 닫아둔 사이에 온 줄 수. 에디터 버튼에 숫자로 띄운다.
    int g_unread = 0;
    // 채팅 창이 떠 있는지. 떠 있으면 읽은 것으로 치고 알림도 띄우지 않는다.
    bool g_chatOpen = false;

    // UTF-8 글자를 하나씩 읽어 멀쩡한 것만 남긴다.
    //
    // 한글은 한 글자가 3바이트다. 바이트 단위로 자르거나 거르면 글자가 반쪽이
    // 나서 화면에 깨진 네모가 뜬다. 그래서 글자 단위로 읽는다.
    std::string cleanText(std::string const& text, std::size_t maxChars) {
        std::string out;
        std::size_t count = 0;
        std::size_t i = 0;
        while (i < text.size() && count < maxChars) {
            auto lead = static_cast<unsigned char>(text[i]);
            std::size_t len = lead < 0x80 ? 1
                : (lead >> 5) == 0x6 ? 2
                : (lead >> 4) == 0xE ? 3
                : (lead >> 3) == 0x1E ? 4 : 0;
            if (len == 0 || i + len > text.size()) { ++i; continue; }

            char32_t code = len == 1 ? lead : len == 2 ? (lead & 0x1F) : len == 3 ? (lead & 0x0F) : (lead & 0x07);
            bool whole = true;
            for (std::size_t k = 1; k < len; ++k) {
                auto next = static_cast<unsigned char>(text[i + k]);
                if ((next & 0xC0) != 0x80) { whole = false; break; }
                code = (code << 6) | (next & 0x3F);
            }
            if (!whole) { ++i; continue; }

            auto overlong = (len == 2 && code < 0x80) || (len == 3 && code < 0x800) || (len == 4 && code < 0x10000);
            auto invalid = code > 0x10FFFF || (code >= 0xD800 && code <= 0xDFFF);
            auto control = code < 0x20 || (code >= 0x7F && code < 0xA0);
            if (!overlong && !invalid && !control) {
                out.append(text, i, len);
                ++count;
            }
            i += len;
        }

        auto first = out.find_first_not_of(' ');
        if (first == std::string::npos) return "";
        auto last = out.find_last_not_of(' ');
        return out.substr(first, last - first + 1);
    }

    bool plainAscii(std::string const& text) {
        for (auto ch : text) {
            if (static_cast<unsigned char>(ch) >= 0x80) return false;
        }
        return true;
    }
}

namespace coop {

    void sendChat(std::string const& text) {
        if (!inRoom()) {
            Notification::create("Join a room first", NotificationIcon::Warning)->show();
            return;
        }

        auto clean = cleanText(text, MAX_CHARS);
        if (clean.empty()) return;

        matjson::Value msg;
        msg["type"] = "chat";
        msg["text"] = clean;
        send(std::move(msg));
    }

    void addChatLine(std::string const& who, std::string const& text) {
        auto name = cleanText(who, 32);
        auto body = cleanText(text, MAX_CHARS);
        if (body.empty()) return;
        if (name.empty()) name = "?";

        g_lines.push_back(fmt::format("{}: {}", name, body));
        while (g_lines.size() > KEEP) g_lines.pop_front();
        if (g_chatOpen) return;
        ++g_unread;

        // 창을 닫아둔 채로도 왔다는 것은 알아야 한다.
        //
        // 알림은 게임 글꼴로 그려져서 한글이 빈칸으로 나온다. 한글이 섞인 말은
        // 내용 대신 "누가 말했다"만 띄우고, 읽는 건 채팅 창에서 한다.
        if (Mod::get()->getSettingValue<bool>("show-notifications")) {
            auto line = g_lines.back();
            auto shown = plainAscii(line) ? line : fmt::format("{} sent a message - open Chat", plainAscii(name) ? name : "Partner");
            Notification::create(shown, NotificationIcon::Info, 4.f)->show();
        }
    }

    void clearChat() {
        g_lines.clear();
        g_unread = 0;
    }

    int unreadChat() {
        return g_unread;
    }

    void markChatRead() {
        g_unread = 0;
    }

    void setChatOpen(bool open) {
        g_chatOpen = open;
        if (open) g_unread = 0;
    }

    std::vector<std::string> chatLines() {
        return { g_lines.begin(), g_lines.end() };
    }

}
