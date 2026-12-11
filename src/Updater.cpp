#include "Coop.hpp"

#include <Geode/ui/Notification.hpp>
#include <Geode/utils/file.hpp>
#include <Geode/utils/web.hpp>

#include <asp/fs.hpp>

#include <atomic>
#include <thread>

using namespace geode::prelude;

// 모드를 게임 안에서 직접 갈아끼운다.
//
// GitHub 릴리스에 늘 같은 주소로 최신 파일을 올려두고, 누르면 그것을 자기
// 자리에 내려받는다. 게임을 다시 켜면 새 것이 올라온다. 누를 때만 받는다.
namespace {
    // "latest" 태그는 빌드할 때마다 덮어써서 주소가 늘 같다.
    constexpr char const* RELEASE_BASE =
        "https://github.com/doongndon/Coop-level-editer/releases/download/latest/";

    // 지금 올라가는 릴리스가 어느 이름표로 만들어지는지.
    // 옛 판은 다른 이름표(com.yourname.coopedit)로 깔려 있어서, 받아봐야
    // 자기 파일이 아니라 못 쓴다. 그건 미리 알아채고 손으로 깔라고 말해준다.
    constexpr char const* MOD_ID = "doongndon.coopedit";

    // 기기마다 파일이 다르다. 남의 기기 파일을 받으면 게임이 켜지지 않는다.
    char const* assetName() {
#if defined(GEODE_IS_WINDOWS)
        return "coopedit-Win64.geode";
#elif defined(GEODE_IS_ANDROID64)
        return "coopedit-Android64.geode";
#elif defined(GEODE_IS_ANDROID32)
        return "coopedit-Android32.geode";
#else
        return nullptr;
#endif
    }

    std::atomic<bool> g_busy = false;

    void finish(bool ok, std::string message) {
        Loader::get()->queueInMainThread([ok, message = std::move(message)]() {
            g_busy = false;
            Notification::create(
                message, ok ? NotificationIcon::Success : NotificationIcon::Error, 6.f
            )->show();
        });
    }
}

namespace coop {

    bool isUpdating() {
        return g_busy;
    }

    std::string modVersion() {
        return Mod::get()->getVersion().toVString();
    }

    // 실제로 도는 코드가 어느 판인지. 빌드할 때 새겨 넣은 값이다.
    std::string builtVersion() {
#ifdef COOP_BUILT_VERSION
        return COOP_BUILT_VERSION;
#else
        return "?";
#endif
    }

    // 파일과 도는 코드가 어긋났는지.
    //
    // 이 경우 무엇을 고쳐도 반영되지 않는데 화면에는 새 버전이 떠서
    // 원인을 찾는 데 오래 걸린다. 눈에 띄게 알려야 한다.
    bool binaryIsStale() {
        auto built = builtVersion();
        return built != "?" && built != modVersion();
    }

    void updateMod() {
        // 두 번 눌러 같은 파일을 동시에 두 번 쓰면 반쯤 쓰인 파일이 남는다.
        if (g_busy.exchange(true)) return;

        auto name = assetName();
        if (!name) {
            finish(false, "No build for this device");
            return;
        }

        // 이름표가 다르면 받아도 못 쓴다.
        if (Mod::get()->getID() != MOD_ID) {
            finish(false, "The mod was renamed. Install the new file by hand");
            return;
        }

        // 다른 실톳에서 Mod를 건드리지 않도록 필요한 것은 여기서 다 꺼내 둔다.
        auto url = std::string(RELEASE_BASE) + name;
        auto target = Mod::get()->getPackagePath();
        auto binaryName = std::string(Mod::get()->getMetadata().getBinaryName());
        auto marker = dirs::getModRuntimeDir() / MOD_ID / "modified-at";

        Notification::create("Downloading the newest build...", NotificationIcon::Loading, 4.f)->show();

        // 내려받는 동안 게임이 멈추면 안 되므로 딴 실톳에서 받는다.
        // 여기서는 게임 화면을 절대 건드리지 않는다. 알림은 메인으로 넘겨서 띄운다.
        std::thread([url, target, binaryName, marker]() {
            auto response = web::WebRequest()
                .followRedirects(true)   // 릴리스 주소는 실제 파일 주소로 한 번 넘어간다
                .timeout(asp::Duration::fromSecs(180))
                .getSync(url);

            if (!response.ok()) {
                finish(false, fmt::format("Download failed (HTTP {})", response.code()));
                return;
            }

            auto const& bytes = response.data();

            // 받은 것이 정말 쓸 수 있는 모드 파일인지 먼저 확인한다.
            //
            // 빌드가 올라가는 도중에 받으면 절반짜리가 온다. 그걸 자리에 앉히면
            // Geode가 풀다가 실패하면서 이미 풀어뒀던 것까지 지워버려서, 다음에
            // 켤 때 모드가 아예 안 켜진다. 그래서 메모리에서 먼저 열어본다.
            //
            // 이사할 때 새 집 문이 열리는지 먼저 확인하고 옛 집 열쇠를 반납하는
            // 것과 같다. 확인 전에는 옛 파일을 건드리지 않는다.
            {
                auto opened = file::Unzip::create(ByteSpan(bytes.data(), bytes.size()));
                if (!opened) {
                    finish(false, "The download was broken. Nothing was changed");
                    return;
                }
                if (!opened.unwrap().hasEntry(binaryName)) {
                    finish(false, "That build has no file for this device");
                    return;
                }
            }

            // 옆에 다 쓴 뒤 자리를 바꾼다. 받다가 끊겨도 옛 파일은 멀쩡하다.
            if (auto written = file::writeBinarySafe(target, ByteSpan(bytes.data(), bytes.size())); !written) {
                finish(false, "Could not replace the mod file");
                return;
            }

            // .geode만 바꾸면 모자란다.
            //
            // Geode는 mod.json은 파일에서 새로 읽지만, 실행할 코드는 예전에
            // 풀어둔 것을 그대로 다시 쓴다. "다시 풀어야 하나"를 판단할 때 보는
            // 표시를 지워서, 다음에 켤 때 무조건 새로 풀게 한다.
            (void)asp::fs::remove(marker);

            finish(true, "Updated! Restart GD to use it");
        }).detach();
    }

}
