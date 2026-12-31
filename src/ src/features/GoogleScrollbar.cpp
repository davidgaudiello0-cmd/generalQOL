#include <Geode/Geode.hpp>
#include <Geode/ui/Scrollbar.hpp>
#include <Geode/ui/NineSlice.hpp>
#include <Geode/modify/GJListLayer.hpp>
#include <Geode/modify/BoomListView.hpp>
#include <Geode/modify/CCScrollLayerExt.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

using namespace geode::prelude;

namespace {
    constexpr float kBarWidth = 6.f;
    constexpr float kGapListLayer = 5.f;
    constexpr float kGapStandalone = 4.f;
    constexpr float kCornerPadListLayer = 6.f;
    constexpr float kCornerPadStandalone = 2.f;

    constexpr GLubyte kTrackOpacity = 42;
    constexpr GLubyte kThumbOpacity = 188;
    constexpr GLubyte kThumbActiveOpacity = 238;

    constexpr float kWheelStep = 48.f;
    constexpr float kWheelSmoothing = 15.f;

    constexpr int kScrollbarZOrder = 100;

    bool isFeatureEnabled() {
        return Mod::get()->getSettingValue<bool>("google-scrollbar");
    }

    // Generates a crisp anti-aliased pill NineSlice in memory (no extra PNG assets needed).
    // Uses 6x24 logical dimensions with 2.5px insets so left + right (5.0) < width (6.0),
    // preventing NineSlice corner distortion at any scrollbar height.
    geode::NineSlice* createPillNineSlice() {
        constexpr unsigned int texW = 6;
        constexpr unsigned int texH = 24;
        constexpr float radius = 2.9f;
        constexpr float inset = 2.5f;

        std::vector<uint8_t> pixels(texW * texH * 4, 0);

        const float cx = (static_cast<float>(texW) - 1.f) * 0.5f;
        const float halfStraightH = (static_cast<float>(texH) * 0.5f) - radius - 0.5f;

        for (unsigned int y = 0; y < texH; ++y) {
            for (unsigned int x = 0; x < texW; ++x) {
                float dx = static_cast<float>(x) - cx;
                float dy = static_cast<float>(y) - (static_cast<float>(texH) - 1.f) * 0.5f;
                float clampedY = std::clamp(dy, -halfStraightH, halfStraightH);
                float dist = std::hypot(dx, dy - clampedY) - radius;

                // Soft 1px SDF edge feathering for smooth pill caps
                float alpha = std::clamp(0.5f - dist, 0.f, 1.f);
                size_t idx = (static_cast<size_t>(y) * texW + x) * 4;
                pixels[idx + 0] = 255;
                pixels[idx + 1] = 255;
                pixels[idx + 2] = 255;
                pixels[idx + 3] = static_cast<uint8_t>(std::lround(alpha * 255.f));
            }
        }

        auto* texture = new CCTexture2D();
        if (!texture->initWithData(
                pixels.data(),
                kCCTexture2DPixelFormat_RGBA8888,
                texW,
                texH,
                CCSize(static_cast<float>(texW), static_cast<float>(texH))
            )) {
            texture->release();
            return nullptr;
        }
        texture->setAntiAliasTexParameters();
        texture->autorelease();

        auto* frame = CCSpriteFrame::createWithTexture(
            texture,
            CCRect(0.f, 0.f, static_cast<float>(texW), static_cast<float>(texH))
        );
        if (!frame) return nullptr;

        geode::NineSlice::Insets insets;
        insets.top = inset;
        insets.bottom = inset;
        insets.left = inset;
        insets.right = inset;

        return geode::NineSlice::createWithSpriteFrame(frame, insets);
    }

    void applyGoogleStyle(geode::Scrollbar* scrollbar) {
        if (!scrollbar) return;

        if (auto* track = createPillNineSlice()) {
            track->setColor({ 0, 0, 0 });
            track->setOpacity(kTrackOpacity);
            scrollbar->setTrack(track);
        }

        if (auto* thumb = createPillNineSlice()) {
            thumb->setColor({ 188, 193, 201 });
            thumb->setOpacity(kThumbOpacity);
            scrollbar->setThumb(thumb);
        }
    }

    // Companion node that keeps the scrollbar positioned flush beside its container,
    // keeps it visible on scrollable lists, highlights the thumb on hover/drag,
    // and provides smooth frame-rate-independent mouse wheel scrolling on desktop.
    class GoogleScrollbarSync final : public CCNode
#ifdef GEODE_IS_DESKTOP
        , public CCMouseDelegate
#endif
    {
    private:
        WeakRef<CCScrollLayerExt> m_target;
        WeakRef<CCNode> m_anchor;
        WeakRef<geode::Scrollbar> m_scrollbar;
        float m_gap = kGapStandalone;
        float m_cornerPad = kCornerPadStandalone;

#ifdef GEODE_IS_DESKTOP
        float m_pendingWheel = 0.f;
        float m_lastAppliedY = 0.f;
        bool m_hasAppliedY = false;
        bool m_mouseRegistered = false;
#endif

        void syncLayoutAndVisibility() {
            auto target = m_target.lock();
            auto anchor = m_anchor.lock();
            auto scrollbar = m_scrollbar.lock();

            if (!scrollbar) return;

            if (!target || !anchor || !target->getParent() || !anchor->getParent()) {
                scrollbar->removeFromParent();
                return;
            }

            auto* parent = scrollbar->getParent();
            if (!parent) return;

            CCSize anchorSize = anchor->getContentSize();
            float barHeight = std::max(24.f, anchorSize.height - 2.f * m_cornerPad);

            // Convert the anchor container's right-middle edge into the scrollbar parent's space
            // so the scrollbar always hugs the list border rather than the screen edge.
            CCPoint rightEdgeWorld = anchor->convertToWorldSpace({ anchorSize.width, anchorSize.height * 0.5f });
            CCPoint rightEdgeLocal = parent->convertToNodeSpace(rightEdgeWorld);

            scrollbar->setContentSize({ kBarWidth, barHeight });
            scrollbar->setPosition({ rightEdgeLocal.x + m_gap, rightEdgeLocal.y });

            if (auto* track = scrollbar->getTrack()) {
                track->setContentSize({ kBarWidth, barHeight });
                track->setOpacity(kTrackOpacity);
            }

            float viewH = target->getContentSize().height;
            float contentH = target->m_contentLayer ? target->m_contentLayer->getContentSize().height : 0.f;
            bool scrollable = contentH > viewH + 1.f;

            scrollbar->setVisible(scrollable);

            if (auto* thumb = scrollbar->getThumb()) {
                GLubyte targetOpacity = kThumbOpacity;
#ifdef GEODE_IS_DESKTOP
                if (scrollable) {
                    CCPoint localMouse = scrollbar->convertToNodeSpace(geode::cocos::getMousePos());
                    CCRect hitRect(
                        -4.f,
                        0.f,
                        scrollbar->getContentSize().width + 8.f,
                        scrollbar->getContentSize().height
                    );
                    if (hitRect.containsPoint(localMouse)) {
                        targetOpacity = kThumbActiveOpacity;
                    }
                }
#endif
                thumb->setOpacity(targetOpacity);
            }
        }

#ifdef GEODE_IS_DESKTOP
        bool isMouseOverTarget(CCScrollLayerExt* target) {
            if (!target || !target->isVisible()) return false;
            for (auto* p = target->getParent(); p; p = p->getParent()) {
                if (!p->isVisible()) return false;
            }
            CCPoint localMouse = target->convertToNodeSpace(geode::cocos::getMousePos());
            CCSize size = target->getContentSize();
            return CCRect(0.f, 0.f, size.width, size.height).containsPoint(localMouse);
        }

        void applySmoothWheel(float dt) {
            if (std::abs(m_pendingWheel) < 0.05f) {
                m_pendingWheel = 0.f;
                m_hasAppliedY = false;
                return;
            }

            auto target = m_target.lock();
            if (!target || !target->m_contentLayer) {
                m_pendingWheel = 0.f;
                m_hasAppliedY = false;
                return;
            }

            float currentY = target->m_contentLayer->getPositionY();

            // Cancel wheel inertia immediately if the user drags the list or scrollbar thumb
            if (m_hasAppliedY && std::abs(currentY - m_lastAppliedY) > 1.5f) {
                m_pendingWheel = 0.f;
                m_hasAppliedY = false;
                return;
            }

            float minY = target->getMinY();
            float maxY = target->getMaxY();
            if (minY >= maxY) {
                m_pendingWheel = 0.f;
                m_hasAppliedY = false;
                return;
            }

            float factor = 1.f - std::exp(-kWheelSmoothing * dt);
            float step = m_pendingWheel * factor;
            float nextY = std::clamp(currentY + step, minY, maxY);

            target->m_contentLayer->setPositionY(nextY);
            m_pendingWheel -= step;
            m_lastAppliedY = nextY;
            m_hasAppliedY = true;

            if (nextY == minY || nextY == maxY) {
                m_pendingWheel = 0.f;
            }
        }
#endif

    public:
        static GoogleScrollbarSync* create(
            CCScrollLayerExt* target,
            CCNode* anchor,
            geode::Scrollbar* scrollbar,
            float gap,
            float cornerPad
        ) {
            auto* ret = new GoogleScrollbarSync();
            if (ret && ret->init()) {
                ret->m_target = target;
                ret->m_anchor = anchor;
                ret->m_scrollbar = scrollbar;
                ret->m_gap = gap;
                ret->m_cornerPad = cornerPad;
                ret->autorelease();
                return ret;
            }
            CC_SAFE_DELETE(ret);
            return nullptr;
        }

        void onEnter() override {
            CCNode::onEnter();
            this->scheduleUpdate();
#ifdef GEODE_IS_DESKTOP
            if (!m_mouseRegistered) {
                if (auto* dispatcher = CCDirector::sharedDirector()->getMouseDispatcher()) {
                    dispatcher->addDelegate(this);
                    m_mouseRegistered = true;
                }
            }
#endif
        }

        void onExit() override {
            this->unscheduleUpdate();
#ifdef GEODE_IS_DESKTOP
            if (m_mouseRegistered) {
                if (auto* dispatcher = CCDirector::sharedDirector()->getMouseDispatcher()) {
                    dispatcher->removeDelegate(this);
                }
                m_mouseRegistered = false;
            }
#endif
            CCNode::onExit();
        }

        void update(float dt) override {
#ifdef GEODE_IS_DESKTOP
            this->applySmoothWheel(dt);
#else
            (void)dt;
#endif
            this->syncLayoutAndVisibility();
        }

#ifdef GEODE_IS_DESKTOP
        bool scrollWheel(float y, float /*x*/) override {
            auto target = m_target.lock();
            if (!target || !target->m_contentLayer) return false;

            float viewH = target->getContentSize().height;
            float contentH = target->m_contentLayer->getContentSize().height;
            if (contentH <= viewH + 1.f) return false;
            if (!this->isMouseOverTarget(target.data())) return false;

            // In Cocos2d-x, positive wheel Y scrolls down (decreasing contentY offset) or up
            // depending on sign; negate to match standard browser scrolling direction.
            m_pendingWheel += -y * kWheelStep;
            return true;
        }
#endif
    };

    class ScrollbarMarker final : public CCObject {
    public:
        WeakRef<geode::Scrollbar> m_scrollbar;

        static ScrollbarMarker* create(geode::Scrollbar* scrollbar) {
            auto* ret = new ScrollbarMarker();
            ret->m_scrollbar = scrollbar;
            ret->autorelease();
            return ret;
        }
    };

    void attachGoogleScrollbar(
        CCScrollLayerExt* target,
        CCNode* anchor,
        CCNode* hostParent,
        float gap,
        float cornerPad
    ) {
        if (!isFeatureEnabled() || !target || !anchor || !hostParent) return;

        // Avoid attaching duplicate scrollbars to nested GJListLayer -> BoomListView -> TableView
        if (auto* existing = typeinfo_cast<ScrollbarMarker*>(
                target->getUserObject("google-scrollbar-marker"_spr)
            )) {
            if (auto sb = existing->m_scrollbar.lock()) {
                sb->setTarget(target);
                return;
            }
        }

        // Skip zero-sized containers (e.g., before layout has initialized)
        if (anchor->getContentSize().width <= 0.f || anchor->getContentSize().height <= 0.f) {
            return;
        }

        auto* scrollbar = geode::Scrollbar::create(target);
        if (!scrollbar) return;

        scrollbar->setID("google-scrollbar"_spr);
        scrollbar->ignoreAnchorPointForPosition(false);
        scrollbar->setAnchorPoint({ 0.f, 0.5f });

        applyGoogleStyle(scrollbar);

        float barHeight = std::max(24.f, anchor->getContentSize().height - 2.f * cornerPad);
        scrollbar->setContentSize({ kBarWidth, barHeight });

        CCPoint rightEdgeWorld = anchor->convertToWorldSpace({
            anchor->getContentSize().width,
            anchor->getContentSize().height * 0.5f
        });
        CCPoint rightEdgeLocal = hostParent->convertToNodeSpace(rightEdgeWorld);
        scrollbar->setPosition({ rightEdgeLocal.x + gap, rightEdgeLocal.y });

        if (auto* sync = GoogleScrollbarSync::create(target, anchor, scrollbar, gap, cornerPad)) {
            sync->setID("google-scrollbar-sync"_spr);
            scrollbar->addChild(sync);
        }

        hostParent->addChild(scrollbar, kScrollbarZOrder);
        target->setUserObject("google-scrollbar-marker"_spr, ScrollbarMarker::create(scrollbar));
    }
}

// 1. GJListLayer: mount the scrollbar directly on GJListLayer beside its right border
//    so it is never clipped by TableView scissor rects and never overlaps corner buttons.
class $modify(QOLGoogleListLayer, GJListLayer) {
    static void onModify(auto& self) {
        (void)self.setHookPriority("GJListLayer::init", Priority::Late);
    }

    bool init(
        BoomListView* listView,
        char const* title,
        cocos2d::ccColor4B color,
        float width,
        float height,
        int type
    ) {
        if (!GJListLayer::init(listView, title, color, width, height, type)) {
            return false;
        }

        if (!isFeatureEnabled() || !listView || !listView->m_tableView) {
            return true;
        }

        // Attach immediately so the standalone CCScrollLayerExt hook skips this TableView
        attachGoogleScrollbar(
            listView->m_tableView,
            this,
            this,
            kGapListLayer,
            kCornerPadListLayer
        );

        return true;
    }
};

// 2. BoomListView / CustomListView: handle standalone list views and post-load refreshes.
class $modify(QOLGoogleBoomListView, BoomListView) {
    static void onModify(auto& self) {
        (void)self.setHookPriority("BoomListView::setupList", Priority::Late);
    }

    void setupList(float yOffset) {
        BoomListView::setupList(yOffset);

        if (!isFeatureEnabled() || !m_tableView) return;

        Ref<BoomListView> selfRef = this;
        Loader::get()->queueInMainThread([selfRef]() {
            auto* table = selfRef->m_tableView;
            if (!table) return;

            if (auto* listLayer = typeinfo_cast<GJListLayer*>(selfRef->getParent())) {
                attachGoogleScrollbar(
                    table,
                    listLayer,
                    listLayer,
                    kGapListLayer,
                    kCornerPadListLayer
                );
            } else if (auto* parent = selfRef->getParent()) {
                attachGoogleScrollbar(
                    table,
                    selfRef.data(),
                    parent,
                    kGapStandalone,
                    kCornerPadStandalone
                );
            }
        });
    }
};

// 3. CCScrollLayerExt (covers TableView, geode::ScrollLayer, and custom GD scroll views).
//    Deferred one frame so the parent node exists and GJListLayer gets priority first.
class $modify(QOLGoogleScrollLayerExt, CCScrollLayerExt) {
    static void onModify(auto& self) {
        (void)self.setHookPriority("CCScrollLayerExt::init", Priority::Late);
    }

    bool init(cocos2d::CCRect rect) {
        if (!CCScrollLayerExt::init(rect)) {
            return false;
        }

        if (!isFeatureEnabled()) return true;

        Ref<CCScrollLayerExt> selfRef = this;
        Loader::get()->queueInMainThread([selfRef]() {
            auto* parent = selfRef->getParent();
            if (!parent) return;

            // If this scroll view already received a scrollbar from GJListLayer or BoomListView, skip.
            if (selfRef->getUserObject("google-scrollbar-marker"_spr)) {
                return;
            }

            // If this scroll view belongs to a BoomListView inside a GJListLayer, anchor to the list border.
            if (auto* boomList = typeinfo_cast<BoomListView*>(parent)) {
                if (auto* listLayer = typeinfo_cast<GJListLayer*>(boomList->getParent())) {
                    attachGoogleScrollbar(
                        selfRef.data(),
                        listLayer,
                        listLayer,
                        kGapListLayer,
                        kCornerPadListLayer
                    );
                    return;
                }
            }

            // Place on the scroll view's parent so m_cutContent scissor clipping never hides it.
            attachGoogleScrollbar(
                selfRef.data(),
                selfRef.data(),
                parent,
                kGapStandalone,
                kCornerPadStandalone
            );
        });

        return true;
    }
};
