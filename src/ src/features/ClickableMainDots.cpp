#include <Geode/Geode.hpp>
#include <Geode/modify/LevelSelectLayer.hpp>

using namespace geode::prelude;

class $modify(QOLClickableDotsLayer, LevelSelectLayer) {
    static void onModify(auto& self) {
        (void)self.setHookPriority("LevelSelectLayer::init", Priority::Late);
    }

    bool init(int page) {
        if (!LevelSelectLayer::init(page)) return false;

        if (!Mod::get()->getSettingValue<bool>("clickable-main-dots")) {
            return true;
        }

        Loader::get()->queueInMainThread([this]() {
            if (!m_scrollLayer || !m_scrollLayer->m_dots) return;

            auto menu = CCMenu::create();
            menu->setID("clickable-main-dots-menu"_spr);
            menu->setPosition({0.f, 0.f});
            this->addChild(menu, 10);

            int index = 0;
            for (auto* dot : CCArrayExt<CCSprite*>(m_scrollLayer->m_dots)) {
                if (!dot) {
                    index++;
                    continue;
                }

                auto hitSprite = CCSprite::create();
                hitSprite->setContentSize({20.f, 20.f});

                auto btn = CCMenuItemExt::createSpriteExtra(
                    hitSprite,
                    [this, index](CCMenuItemSpriteExtra*) {
                        if (!m_scrollLayer || !m_scrollLayer->m_extendedLayer) return;

                        // Stop any active slide animation so it never overshoots
                        m_scrollLayer->m_extendedLayer->stopAllActions();

                        float pageWidth = CCDirector::sharedDirector()->getWinSize().width;
                        CCPoint targetPos = {-index * pageWidth, m_scrollLayer->m_extendedLayer->getPositionY()};

                        m_scrollLayer->m_page = index;
                        m_scrollLayer->m_extendedLayer->setPosition(targetPos);
                        m_scrollLayer->selectPage(index);
                        this->scrollLayerMoved(targetPos);
                    }
                );

                auto worldPos = dot->convertToWorldSpaceAR({0.f, 0.f});
                btn->setPosition(menu->convertToNodeSpace(worldPos));
                btn->setID(fmt::format("main-dot-btn-{}", index));
                menu->addChild(btn);

                index++;
            }
        });

        return true;
    }
};
