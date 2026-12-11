#include "Coop.hpp"

using namespace geode::prelude;

namespace {
    // 예전 버전에서는 서버 주소를 직접 쳐 넣게 되어 있었고, 입력칸이 : 와 . 를
    // 걸러버리는 문제가 있었다. 그래서 "WSSCOOPLEVELEDITERONRENDERCOM" 같은
    // 망가진 값이 저장에 남아 있을 수 있다.
    //
    // 저장된 값은 mod.json의 기본값보다 우선하므로, 새 기본값을 넣어도
    // 그 사람에게는 적용되지 않는다. 그래서 여기서 한 번 고쳐준다.
    // 점이 하나도 없는 주소는 정상적인 주소일 수가 없다.
    void repairServerUrl() {
        auto url = Mod::get()->getSettingValue<std::string>("server-url");
        if (url.find('.') != std::string::npos) return;

        if (auto setting = Mod::get()->getSetting("server-url")) {
            setting->reset();
            log::info("망가진 서버 주소 \"{}\" 를 기본값으로 되돌렸습니다", url);
        }
    }
}

$on_mod(Loaded) {
    repairServerUrl();
    // 자동 접속을 꺼둔 사람에게는 몰래 붙지 않는다. 방 창을 열면 그때 붙는다.
    if (Mod::get()->getSettingValue<bool>("auto-join")) coop::connect();

    // 설정 화면에서 서버 주소를 바꾸면 곧바로 다시 연결한다.
    listenForSettingChanges<std::string>("server-url", [](std::string) {
        coop::connect();
    });
}
