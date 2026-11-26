#include <Geode/Geode.hpp>
#include <Geode/modify/EditorUI.hpp>
#include <cmath>

using namespace geode::prelude;

namespace {
    constexpr float kPi = 3.14159265358979f;
    constexpr float kUnitsPerBlock = 30.f;
    constexpr int kSquareObjectID = 211; // plain colorable square, stretched into a line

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
}

class $modify(DrawEditorUI, EditorUI) {
    struct Fields {
        bool m_drawMode = false;
        bool m_dragging = false;
        CCPoint m_start;
        CCPoint m_end;
        CCDrawNode* m_preview = nullptr;
        CCMenuItemSpriteExtra* m_button = nullptr;
    };

    bool init(LevelEditorLayer* editorLayer) {
        if (!EditorUI::init(editorLayer)) return false;

        auto winSize = CCDirector::get()->getWinSize();

        auto menu = CCMenu::create();
        menu->setID("drawing-tool-menu"_spr);
        menu->setPosition({ 0.f, 0.f });

        auto sprite = ButtonSprite::create("Draw", "bigFont.fnt", "GJ_button_04.png", .6f);
        sprite->setScale(.65f);
        auto button = CCMenuItemSpriteExtra::create(sprite, this, menu_selector(DrawEditorUI::onToggleDraw));
        button->setID("draw-toggle-button"_spr);
        button->setPosition({ 38.f, winSize.height / 2.f + 30.f });
        menu->addChild(button);
        this->addChild(menu, 100);
        m_fields->m_button = button;

        auto preview = CCDrawNode::create();
        preview->setID("draw-preview"_spr);
        m_editorLayer->m_objectLayer->addChild(preview, 9999);
        m_fields->m_preview = preview;

        return true;
    }

    void onToggleDraw(CCObject*) {
        m_fields->m_drawMode = !m_fields->m_drawMode;
        m_fields->m_dragging = false;
        if (m_fields->m_preview) m_fields->m_preview->clear();
        if (auto sprite = typeinfo_cast<ButtonSprite*>(m_fields->m_button->getNormalImage())) {
            sprite->updateBGImage(m_fields->m_drawMode ? "GJ_button_02.png" : "GJ_button_04.png");
        }
    }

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
        m_editorLayer->createObjectsFromString(objString, true, true);
    }

    bool ccTouchBegan(CCTouch* touch, CCEvent* event) {
        if (!m_fields->m_drawMode) return EditorUI::ccTouchBegan(touch, event);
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
