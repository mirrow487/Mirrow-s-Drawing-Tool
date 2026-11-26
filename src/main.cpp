#include <Geode/Geode.hpp>
#include <Geode/modify/EditorUI.hpp>
#include <Geode/ui/GeodeUI.hpp>
#include <cmath>

using namespace geode::prelude;

namespace {
    constexpr float kPi = 3.14159265358979f;
    constexpr float kUnitsPerBlock = 30.f;
    constexpr int kSquareObjectID = 211; // plain colorable square, stretched into a line
    constexpr int kBuildMode = 2;         // EditorUI::m_selectedMode value for the Build tab

    double settingThickness() {
        return Mod::get()->getSettingValue<double>("thickness");
    }
    int64_t settingColor() {
        return Mod::get()->getSettingValue<int64_t>("color-channel");
    }
    int64_t settingZOrder() {
        return Mod::get()->getSettingValue<int64_t>("z-order");
    }
    bool settingAngleSnap() {
        return Mod::get()->getSettingValue<bool>("angle-snap");
    }

    ButtonSprite* makeBarButton(char const* text) {
        auto spr = ButtonSprite::create(text, "bigFont.fnt", "GJ_button_04.png", .5f);
        float target = 38.f;
        float size = std::max(spr->getContentSize().width, spr->getContentSize().height);
        if (size > 0.f) spr->setScale(target / size);
        return spr;
    }
}

class $modify(DrawEditorUI, EditorUI) {
    struct Fields {
        bool m_dragging = false;
        int m_tabIndex = -1;
        CCPoint m_start;
        CCPoint m_end;
        CCDrawNode* m_preview = nullptr;
    };

    bool init(LevelEditorLayer* editorLayer) {
        if (!EditorUI::init(editorLayer)) return false;

        auto preview = CCDrawNode::create();
        preview->setID("draw-preview"_spr);
        m_editorLayer->m_objectLayer->addChild(preview, 9999);
        m_fields->m_preview = preview;

        this->addDrawTab();
        return true;
    }

    // ---------- build tab ----------

    void addDrawTab() {
        if (!m_tabsMenu || !m_tabsArray || !m_createButtonBars) return;
        if (m_tabsArray->count() == 0 || m_createButtonBars->count() == 0) return;

        int index = static_cast<int>(m_tabsArray->count());

        // tab button
        auto makeTabSprite = [](char const* frame) {
            auto spr = CCSprite::createWithSpriteFrameName(frame);
            auto label = CCLabelBMFont::create("Draw", "bigFont.fnt");
            label->setScale(.28f);
            label->setPosition(spr->getContentSize() / 2.f + CCPoint(0.f, 1.f));
            spr->addChild(label);
            return spr;
        };
        auto tab = CCMenuItemToggler::create(
            makeTabSprite("GJ_tabOff_001.png"), makeTabSprite("GJ_tabOn_001.png"),
            this, menu_selector(EditorUI::onSelectBuildTab)
        );
        tab->setTag(index);
        tab->setID("draw-tab"_spr);

        // place after the last tab, then squeeze all tabs so they fit on screen
        auto last = static_cast<CCNode*>(m_tabsArray->lastObject());
        float spacing = 30.f;
        if (m_tabsArray->count() >= 2) {
            auto prev = static_cast<CCNode*>(m_tabsArray->objectAtIndex(m_tabsArray->count() - 2));
            spacing = last->getPositionX() - prev->getPositionX();
        }
        tab->setPosition(last->getPosition() + CCPoint(spacing, 0.f));
        tab->setScale(last->getScale());
        m_tabsMenu->addChild(tab);
        m_tabsArray->addObject(tab);

        auto winSize = CCDirector::get()->getWinSize();
        auto first = static_cast<CCNode*>(m_tabsArray->objectAtIndex(0));
        float firstWorld = m_tabsMenu->convertToWorldSpace(first->getPosition()).x;
        float lastWorld = m_tabsMenu->convertToWorldSpace(tab->getPosition()).x;
        float maxRight = winSize.width - 20.f;
        if (lastWorld > maxRight && m_tabsArray->count() > 1) {
            float factor = (maxRight - firstWorld) / (lastWorld - firstWorld);
            float baseX = first->getPositionX();
            for (unsigned i = 0; i < m_tabsArray->count(); i++) {
                auto t = static_cast<CCNode*>(m_tabsArray->objectAtIndex(i));
                t->setPositionX(baseX + (t->getPositionX() - baseX) * factor);
                t->setScale(t->getScale() * std::max(.6f, factor));
            }
        }

        // button bar for the tab
        auto items = CCArray::create();
        auto addItem = [&](char const* text, SEL_MenuHandler sel) {
            auto btn = CCMenuItemSpriteExtra::create(makeBarButton(text), this, sel);
            items->addObject(btn);
        };
        addItem("Thin", menu_selector(DrawEditorUI::onThinner));
        addItem("Thick", menu_selector(DrawEditorUI::onThicker));
        addItem("Snap", menu_selector(DrawEditorUI::onToggleSnap));
        addItem("Set", menu_selector(DrawEditorUI::onOpenSettings));

        auto refBar = static_cast<EditButtonBar*>(m_createButtonBars->objectAtIndex(0));
        auto gm = GameManager::get();
        int cols = gm->getIntGameVariable("0049");
        int rows = gm->getIntGameVariable("0050");
        if (cols <= 0) cols = 6;
        if (rows <= 0) rows = 2;
        auto bar = EditButtonBar::create(items, refBar->getPosition(), index, false, cols, rows);
        bar->setID("draw-button-bar"_spr);
        bar->setVisible(false);
        refBar->getParent()->addChild(bar, refBar->getZOrder());
        m_createButtonBars->addObject(bar);

        m_fields->m_tabIndex = index;
    }

    bool drawActive() {
        return m_fields->m_tabIndex >= 0
            && m_selectedMode == kBuildMode
            && m_selectedTab == m_fields->m_tabIndex;
    }

    void notify(std::string const& text) {
        Notification::create(text, NotificationIcon::None, .8f)->show();
    }

    void onThinner(CCObject*) {
        double v = std::max(0.03, std::round((settingThickness() - 0.05) * 100.0) / 100.0);
        Mod::get()->setSettingValue<double>("thickness", v);
        this->notify(fmt::format("Thickness: {:.2f}", v));
    }

    void onThicker(CCObject*) {
        double v = std::min(5.0, std::round((settingThickness() + 0.05) * 100.0) / 100.0);
        Mod::get()->setSettingValue<double>("thickness", v);
        this->notify(fmt::format("Thickness: {:.2f}", v));
    }

    void onToggleSnap(CCObject*) {
        bool v = !settingAngleSnap();
        Mod::get()->setSettingValue<bool>("angle-snap", v);
        this->notify(v ? "Angle snap: ON" : "Angle snap: OFF");
    }

    void onOpenSettings(CCObject*) {
        geode::openSettingsPopup(Mod::get());
    }

    // ---------- drawing ----------

    CCPoint toLevel(CCTouch* touch) {
        return m_editorLayer->m_objectLayer->convertToNodeSpace(touch->getLocation());
    }

    CCPoint snapEnd(CCPoint start, CCPoint end) {
        if (!settingAngleSnap()) return end;
        auto d = end - start;
        float len = std::sqrt(d.x * d.x + d.y * d.y);
        if (len < 0.01f) return end;
        float step = 15.f * kPi / 180.f;
        float ang = std::round(std::atan2(d.y, d.x) / step) * step;
        return start + CCPoint(std::cos(ang) * len, std::sin(ang) * len);
    }

    void updatePreview() {
        auto preview = m_fields->m_preview;
        if (!preview) return;
        preview->clear();
        float radius = std::max(0.5f, static_cast<float>(settingThickness()) * kUnitsPerBlock / 2.f);
        preview->drawSegment(m_fields->m_start, m_fields->m_end, radius, ccc4f(1.f, 1.f, 1.f, .55f));
    }

    void createLine(CCPoint a, CCPoint b) {
        auto d = b - a;
        float len = std::sqrt(d.x * d.x + d.y * d.y);
        if (len < 2.f) return;

        auto mid = (a + b) / 2.f;
        float angle = -std::atan2(d.y, d.x) * 180.f / kPi; // GD rotation is clockwise
        auto channel = settingColor();
        auto objString = fmt::format(
            "1,{},2,{:.2f},3,{:.2f},6,{:.3f},21,{},22,{},25,{},128,{:.4f},129,{:.4f},64,1,67,1",
            kSquareObjectID, mid.x, mid.y, angle, channel, channel, settingZOrder(),
            len / kUnitsPerBlock, settingThickness()
        );
        auto objs = m_editorLayer->createObjectsFromString(objString, true, true);
        if (!objs || objs->count() == 0) return;

        // the saved position and the on-screen position are offset; move the
        // new object so its center lands exactly where the line was drawn
        auto obj = static_cast<GameObject*>(objs->objectAtIndex(0));
        auto delta = mid - obj->getPosition();
        if (std::abs(delta.x) > 0.01f || std::abs(delta.y) > 0.01f) {
            this->moveObject(obj, delta);
        }
    }

    bool ccTouchBegan(CCTouch* touch, CCEvent* event) {
        if (!this->drawActive()) return EditorUI::ccTouchBegan(touch, event);
        if (touch->getLocation().y < m_toolbarHeight) return EditorUI::ccTouchBegan(touch, event);

        m_fields->m_dragging = true;
        m_fields->m_start = toLevel(touch);
        m_fields->m_end = m_fields->m_start;
        this->updatePreview();
        return true;
    }

    void ccTouchMoved(CCTouch* touch, CCEvent* event) {
        if (!m_fields->m_dragging) return EditorUI::ccTouchMoved(touch, event);
        m_fields->m_end = this->snapEnd(m_fields->m_start, toLevel(touch));
        this->updatePreview();
    }

    void ccTouchEnded(CCTouch* touch, CCEvent* event) {
        if (!m_fields->m_dragging) return EditorUI::ccTouchEnded(touch, event);
        m_fields->m_dragging = false;
        if (m_fields->m_preview) m_fields->m_preview->clear();
        m_fields->m_end = this->snapEnd(m_fields->m_start, toLevel(touch));
        this->createLine(m_fields->m_start, m_fields->m_end);
    }

    void ccTouchCancelled(CCTouch* touch, CCEvent* event) {
        if (!m_fields->m_dragging) return EditorUI::ccTouchCancelled(touch, event);
        m_fields->m_dragging = false;
        if (m_fields->m_preview) m_fields->m_preview->clear();
    }
};
