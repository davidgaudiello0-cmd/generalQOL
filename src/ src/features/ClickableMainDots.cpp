#include <Geode/Geode.hpp>
#include <Geode/modify/BoomScrollLayer.hpp>
#include <Geode/modify/LevelSelectLayer.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

using namespace geode::prelude;

namespace {
    void syncDotMenu(LevelSelectLayer* layer, CCMenu* menu) {
        if (!layer || !menu || !layer->m_scrollLayer || !layer->m_scrollLayer->m_dots) {
            return;
        }

        auto* scroll = layer->m_scrollLayer;
        auto* dots = scroll->m_dots;
        unsigned int dotCount = dots->count();
        if (dotCount == 0) {
            return;
        }

        // Convert every dot center to world space so alignment works regardless of parent hierarchy.
        std::vector<CCPoint> worldPositions;
        worldPositions.reserve(dotCount);
        for (unsigned int i = 0; i < dotCount; ++i) {
            auto* dot = typeinfo_cast<CCSprite*>(dots->objectAtIndex(i));
            if (!dot || !dot->getParent()) {
                worldPositions.emplace_back(0.f, 0.f);
                continue;
            }
            worldPositions.push_back(dot->convertToWorldSpace(dot->getContentSize() * 0.5f));
        }

        // Clamp horizontal hit width to the spacing between adjacent dots so buttons never overlap.
        float minSpacing = std::numeric_limits<float>::max();
        for (unsigned int i = 0; i < dotCount; ++i) {
            auto* dotA = typeinfo_cast<CCSprite*>(dots->objectAtIndex(i));
            if (!dotA || !dotA->getParent()) {
                continue;
            }
            for (unsigned int j = i + 1; j < dotCount; ++j) {
                auto* dotB = typeinfo_cast<CCSprite*>(dots->objectAtIndex(j));
                if (!dotB || !dotB->getParent()) {
                    continue;
                }
                float dx = std::abs(worldPositions[i].x - worldPositions[j].x);
                float dy = std::abs(worldPositions[i].y - worldPositions[j].y);
                if (dx > 0.5f && dy < 12.f) {
                    minSpacing = std::min(minSpacing, dx);
                }
            }
        }

        float maxHitWidth = (minSpacing < std::numeric_limits<float>::max())
            ? std::clamp(minSpacing - 1.f, 8.f, 22.f)
            : 16.f;

        bool layerVisible = scroll->isVisible();
        for (unsigned int i = 0; i < dotCount; ++i) {
            auto* btn = typeinfo_cast<CCMenuItemSpriteExtra*>(
                menu->getChildByTag(static_cast<int>(i))
            );
            if (!btn) {
                continue;
            }

            auto* dot = typeinfo_cast<CCSprite*>(dots->objectAtIndex(i));
            if (!dot || !dot->getParent()) {
                btn->setVisible(false);
                btn->setEnabled(false);
                continue;
            }

            bool active = layerVisible && dot->isVisible();
            btn->setVisible(active);
            btn->setEnabled(active);

            btn->setPosition(menu->convertToNodeSpace(worldPositions[i]));

            CCSize rawSize = dot->getContentSize();
            float scaledW = std::abs(rawSize.width * dot->getScaleX());
            float scaledH = std::abs(rawSize.height * dot->getScaleY());

            float hitWidth = std::clamp(std::max(scaledW + 6.f, 12.f), 8.f, maxHitWidth);
            float hitHeight = std::max(scaledH + 10.f, 20.f);

            btn->setContentSize({hitWidth, hitHeight});
            if (auto* hitbox = btn->getNormalImage()) {
                hitbox->setContentSize({hitWidth, hitHeight});
                hitbox->setPosition({hitWidth * 0.5f, hitHeight * 0.5f});
            }
        }
    }

    void setupDotMenu(LevelSelectLayer* layer) {
        if (!layer || !layer->m_scrollLayer || !layer->m_scrollLayer->m_dots) {
            return;
        }

        if (auto* existing = layer->getChildByID("clickable-main-dots-menu"_spr)) {
            existing->removeFromParent();
        }

        if (!Mod::get()->getSettingValue<bool>("clickable-main-dots")) {
            return;
        }

        auto* scroll = layer->m_scrollLayer;
        auto* dots = scroll->m_dots;
        unsigned int dotCount = dots->count();
        if (dotCount == 0) {
            return;
        }

        auto* menu = CCMenu::create();
        menu->setID("clickable-main-dots-menu"_spr);
        menu->setPosition({0.f, 0.f});
        menu->setAnchorPoint({0.f, 0.f});
        menu->setContentSize(layer->getContentSize());
        menu->ignoreAnchorPointForPosition(false);

        for (unsigned int i = 0; i < dotCount; ++i) {
            int pageIndex = static_cast<int>(i);

            auto* hitbox = CCNode::create();
            hitbox->setAnchorPoint({0.5f, 0.5f});
            hitbox->setContentSize({16.f, 20.f});

            auto* btn = CCMenuItemExt::createSpriteExtra(
                hitbox,
                [pageIndex](CCMenuItemSpriteExtra* sender) {
                    if (!Mod::get()->getSettingValue<bool>("clickable-main-dots")) {
                        return;
                    }

                    auto* parentMenu = sender ? sender->getParent() : nullptr;
                    auto* levelSelect = parentMenu
                        ? typeinfo_cast<LevelSelectLayer*>(parentMenu->getParent())
                        : nullptr;
                    if (!levelSelect || !levelSelect->m_scrollLayer) {
                        return;
                    }

                    auto* scrollLayer = levelSelect->m_scrollLayer;
                    if (!scrollLayer->m_dots || pageIndex < 0 ||
                        static_cast<unsigned int>(pageIndex) >= scrollLayer->m_dots->count()) {
                        return;
                    }

                    scrollLayer->moveToPage(pageIndex);
                    scrollLayer->updateDots(0.f);
                }
            );

            btn->setTag(pageIndex);
            btn->setAnchorPoint({0.5f, 0.5f});
            btn->ignoreAnchorPointForPosition(false);
            menu->addChild(btn);
        }

        layer->addChild(menu, std::max(scroll->getZOrder() + 1, 10));
        syncDotMenu(layer, menu);
    }
}

class $modify(ClickableDotsLevelSelectLayer, LevelSelectLayer) {
    bool init(int page) {
        if (!LevelSelectLayer::init(page)) {
            return false;
        }

        setupDotMenu(this);
        return true;
    }
};

class $modify(ClickableDotsBoomScrollLayer, BoomScrollLayer) {
    void updateDots(float dt) {
        BoomScrollLayer::updateDots(dt);

        // Only affect the BoomScrollLayer owned by LevelSelectLayer.
        auto* levelSelect = typeinfo_cast<LevelSelectLayer*>(this->getParent());
        if (!levelSelect || levelSelect->m_scrollLayer != this) {
            return;
        }

        if (!Mod::get()->getSettingValue<bool>("clickable-main-dots")) {
            if (auto* existing = levelSelect->getChildByID("clickable-main-dots-menu"_spr)) {
                existing->setVisible(false);
            }
            return;
        }

        if (!this->m_dots) {
            return;
        }

        auto* menu = typeinfo_cast<CCMenu*>(
            levelSelect->getChildByID("clickable-main-dots-menu"_spr)
        );
        if (!menu || menu->getChildrenCount() != this->m_dots->count()) {
            setupDotMenu(levelSelect);
            return;
        }

        menu->setVisible(true);
        syncDotMenu(levelSelect, menu);
    }
};
