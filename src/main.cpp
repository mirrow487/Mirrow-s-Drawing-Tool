#include <Geode/Geode.hpp>
#include <Geode/modify/EditorUI.hpp>
#include <Geode/ui/GeodeUI.hpp>
#include <Geode/utils/file.hpp>
#include <asp/fs/fs.hpp>
#include <Geode/utils/async.hpp>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <vector>

using namespace geode::prelude;

namespace {
    constexpr float kPi = 3.14159265358979f;
    constexpr float kUnitsPerBlock = 30.f;
    constexpr int kSquareObjectID = 211;  // plain colorable square (1x1 block)
    constexpr int kCircleObjectID = 3621; // plain colorable filled circle (1x1 block)
    constexpr int kBuildMode = 2;         // EditorUI::m_selectedMode value for Build

    enum class Tool { Line, Brush, Rect, Circle, MoveRef };

    double settingThickness() { return Mod::get()->getSettingValue<double>("thickness"); }
    int64_t settingColor() { return Mod::get()->getSettingValue<int64_t>("color-channel"); }
    int64_t settingZOrder() { return Mod::get()->getSettingValue<int64_t>("z-order"); }
    bool settingAngleSnap() { return Mod::get()->getSettingValue<bool>("angle-snap"); }
    bool settingShapeFill() { return Mod::get()->getSettingValue<bool>("shape-fill"); }
    double settingBrushSmoothing() { return Mod::get()->getSettingValue<double>("brush-smoothing"); }

    ButtonSprite* makeBarButton(char const* text) {
        return ButtonSprite::create(text, 46, true, "bigFont.fnt", "GJ_button_04.png", 30.f, .45f);
    }

    float dist(CCPoint a, CCPoint b) {
        auto d = b - a;
        return std::sqrt(d.x * d.x + d.y * d.y);
    }

    // Ramer–Douglas–Peucker: keeps the stroke shape with as few points as possible
    void simplify(std::vector<CCPoint> const& pts, size_t a, size_t b, float eps, std::vector<bool>& keep) {
        if (b <= a + 1) return;
        auto A = pts[a], B = pts[b];
        float len = dist(A, B);
        float best = -1.f;
        size_t idx = a;
        for (size_t i = a + 1; i < b; i++) {
            float d;
            if (len < 0.001f) d = dist(pts[i], A);
            else d = std::abs((B.x - A.x) * (A.y - pts[i].y) - (A.x - pts[i].x) * (B.y - A.y)) / len;
            if (d > best) { best = d; idx = i; }
        }
        if (best > eps) {
            keep[idx] = true;
            simplify(pts, a, idx, eps, keep);
            simplify(pts, idx, b, eps, keep);
        }
    }

}

class $modify(DrawEditorUI, EditorUI) {
    struct Fields {
        bool m_dragging = false;
        int m_tabIndex = -1;
        Tool m_tool = Tool::Line;
        CCPoint m_start;
        CCPoint m_end;
        std::vector<CCPoint> m_stroke;
        CCDrawNode* m_preview = nullptr;
        std::vector<std::pair<Tool, CCMenuItemSpriteExtra*>> m_toolButtons;
        CCMenuItemSpriteExtra* m_snapButton = nullptr;
        CCMenu* m_panel = nullptr;
        // reference image
        CCSprite* m_ref = nullptr;
        std::string m_refPath;
        CCPoint m_refDragOffset;
        bool m_refShown = true;
    };

    bool init(LevelEditorLayer* editorLayer) {
        if (!EditorUI::init(editorLayer)) return false;

        auto preview = CCDrawNode::create();
        preview->setID("draw-preview"_spr);
        m_editorLayer->m_objectLayer->addChild(preview, 9999);
        m_fields->m_preview = preview;

        this->addDrawTab();
        this->loadSavedReference();
        this->schedule(schedule_selector(DrawEditorUI::updateDrawPanel), 0.f);
        return true;
    }

    // =========================================================
    // Build tab
    // =========================================================

    void addDrawTab() {
        if (!m_tabsMenu || !m_tabsArray || !m_createButtonBars) return;
        if (m_tabsArray->count() == 0 || m_createButtonBars->count() == 0) return;

        int index = static_cast<int>(m_tabsArray->count());

        auto makeTabSprite = [](char const* frame) {
            auto spr = CCSprite::createWithSpriteFrameName(frame);
            auto icon = CCSprite::createWithSpriteFrameName("m_icon.png"_spr);
            if (icon) {
                float target = spr->getContentSize().height * .78f;
                icon->setScale(target / std::max(1.f, icon->getContentSize().height));
                icon->setPosition(spr->getContentSize() / 2.f + CCPoint(0.f, 1.f));
                spr->addChild(icon);
            }
            return spr;
        };
        auto tab = CCMenuItemToggler::create(
            makeTabSprite("GJ_tabOff_001.png"), makeTabSprite("GJ_tabOn_001.png"),
            this, menu_selector(EditorUI::onSelectBuildTab)
        );
        tab->setTag(index);
        tab->setID("draw-tab"_spr);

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

        // The game expects one button bar per tab; ours stays empty because
        // the tools live in our own panel below.
        auto dummyItems = CCArray::create();
        dummyItems->addObject(CCMenuItemSpriteExtra::create(CCSprite::create(), this, nullptr));
        auto refBar = static_cast<EditButtonBar*>(m_createButtonBars->objectAtIndex(0));
        auto bar = EditButtonBar::create(dummyItems, refBar->getPosition(), index, false, 6, 2);
        bar->setID("draw-button-bar"_spr);
        bar->setVisible(false);
        bar->setScale(0.f);
        refBar->getParent()->addChild(bar, refBar->getZOrder());
        m_createButtonBars->addObject(bar);
        m_fields->m_tabIndex = index;

        // ---- our panel: two rows inside the build area ----
        auto panel = CCMenu::create();
        panel->setID("draw-panel"_spr);
        panel->setPosition({ 0.f, 0.f });
        panel->setVisible(false);
        this->addChild(panel, 101);
        m_fields->m_panel = panel;

        float left = winSize.width * .19f;
        float right = winSize.width * .81f;
        float rowTop = m_toolbarHeight * .70f;
        float rowBottom = m_toolbarHeight * .30f;

        auto placeRow = [&](std::vector<CCMenuItemSpriteExtra*> const& row, float y) {
            if (row.empty()) return;
            float step = (right - left) / static_cast<float>(row.size());
            for (size_t i = 0; i < row.size(); i++) {
                row[i]->setPosition({ left + step * (i + .5f), y });
                float w = row[i]->getContentSize().width;
                if (w > step - 4.f) row[i]->setScale((step - 4.f) / w);
                row[i]->m_baseScale = row[i]->getScale();
            }
        };
        auto make = [&](char const* text, SEL_MenuHandler sel) {
            auto btn = CCMenuItemSpriteExtra::create(makeBarButton(text), this, sel);
            panel->addChild(btn);
            return btn;
        };
        auto makeTool = [&](char const* text, Tool tool) {
            auto btn = make(text, menu_selector(DrawEditorUI::onSelectTool));
            btn->setTag(static_cast<int>(tool));
            m_fields->m_toolButtons.push_back({ tool, btn });
            return btn;
        };

        std::vector<CCMenuItemSpriteExtra*> row1 = {
            makeTool("Line", Tool::Line),
            makeTool("Brush", Tool::Brush),
            makeTool("Rect", Tool::Rect),
            makeTool("Circle", Tool::Circle),
            make("Thin", menu_selector(DrawEditorUI::onThinner)),
            make("Thick", menu_selector(DrawEditorUI::onThicker)),
            (m_fields->m_snapButton = make("Snap", menu_selector(DrawEditorUI::onToggleSnap))),
            make("Fill", menu_selector(DrawEditorUI::onToggleFill)),
            make("Set", menu_selector(DrawEditorUI::onOpenSettings)),
        };
        std::vector<CCMenuItemSpriteExtra*> row2 = {
            make("Image", menu_selector(DrawEditorUI::onPickReference)),
            makeTool("Move", Tool::MoveRef),
            make("Size-", menu_selector(DrawEditorUI::onRefSmaller)),
            make("Size+", menu_selector(DrawEditorUI::onRefBigger)),
            make("Fade-", menu_selector(DrawEditorUI::onRefLessOpaque)),
            make("Fade+", menu_selector(DrawEditorUI::onRefMoreOpaque)),
            make("Hide", menu_selector(DrawEditorUI::onRefToggleVisible)),
            make("Del", menu_selector(DrawEditorUI::onRefRemove)),
        };
        placeRow(row1, rowTop);
        placeRow(row2, rowBottom);

        auto refLabel = CCLabelBMFont::create("Reference", "goldFont.fnt");
        refLabel->setScale(.4f);
        refLabel->setPosition({ left + 4.f, (rowTop + rowBottom) / 2.f + 2.f });
        refLabel->setAnchorPoint({ 0.f, .5f });
        refLabel->setOpacity(150);
        panel->addChild(refLabel);

        this->refreshToolButtons();
    }

    void updateDrawPanel(float) {
        bool open = this->drawTabOpen() && this->isVisible();
        if (m_fields->m_panel) m_fields->m_panel->setVisible(open);
        if (m_fields->m_ref) {
            bool playing = m_editorLayer->m_playbackMode == PlaybackMode::Playing;
            m_fields->m_ref->setVisible(m_fields->m_refShown && !playing);
        }
    }

    bool drawTabOpen() {
        return m_fields->m_tabIndex >= 0
            && m_selectedMode == kBuildMode
            && m_selectedTab == m_fields->m_tabIndex;
    }

    void notify(std::string const& text) {
        Notification::create(text, NotificationIcon::None, .8f)->show();
    }

    void refreshToolButtons() {
        for (auto& [tool, btn] : m_fields->m_toolButtons) {
            if (auto spr = typeinfo_cast<ButtonSprite*>(btn->getNormalImage())) {
                spr->updateBGImage(tool == m_fields->m_tool ? "GJ_button_02.png" : "GJ_button_04.png");
            }
        }
        if (m_fields->m_snapButton) {
            if (auto spr = typeinfo_cast<ButtonSprite*>(m_fields->m_snapButton->getNormalImage())) {
                spr->updateBGImage(settingAngleSnap() ? "GJ_button_02.png" : "GJ_button_04.png");
            }
        }
    }

    void onSelectTool(CCObject* sender) {
        m_fields->m_tool = static_cast<Tool>(static_cast<CCNode*>(sender)->getTag());
        m_fields->m_dragging = false;
        if (m_fields->m_preview) m_fields->m_preview->clear();
        this->refreshToolButtons();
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
        this->refreshToolButtons();
        this->notify(v ? "Angle snap: ON" : "Angle snap: OFF");
    }

    void onToggleFill(CCObject*) {
        bool v = !settingShapeFill();
        Mod::get()->setSettingValue<bool>("shape-fill", v);
        this->notify(v ? "Rect: filled" : "Rect: outline");
    }

    void onOpenSettings(CCObject*) {
        geode::openSettingsPopup(Mod::get());
    }

    // =========================================================
    // Object creation
    // =========================================================

    CCPoint toLevel(CCTouch* touch) {
        return m_editorLayer->m_objectLayer->convertToNodeSpace(touch->getLocation());
    }

    // creates one object and moves it so its center is exactly at `center`
    void placeObject(int id, CCPoint center, float angle, float sx, float sy) {
        auto channel = settingColor();
        auto objString = fmt::format(
            "1,{},2,{:.2f},3,{:.2f},6,{:.3f},21,{},22,{},25,{},128,{:.4f},129,{:.4f},64,1,67,1",
            id, center.x, center.y, angle, channel, channel, settingZOrder(), sx, sy
        );
        auto objs = m_editorLayer->createObjectsFromString(objString, true, true);
        if (!objs || objs->count() == 0) return;
        auto obj = static_cast<GameObject*>(objs->objectAtIndex(0));
        auto delta = center - obj->getPosition();
        if (std::abs(delta.x) > 0.01f || std::abs(delta.y) > 0.01f) {
            this->moveObject(obj, delta);
        }
    }

    // a straight bar from a to b; `extend` adds length at both ends (used for brush joints)
    void placeSegment(CCPoint a, CCPoint b, float extendA = 0.f, float extendB = 0.f) {
        auto d = b - a;
        float len = dist(a, b);
        if (len < 0.5f) return;
        auto dir = d / len;
        a = a - dir * extendA;
        b = b + dir * extendB;
        len += extendA + extendB;
        float angle = -std::atan2(d.y, d.x) * 180.f / kPi; // GD rotation is clockwise
        this->placeObject(kSquareObjectID, (a + b) / 2.f, angle, len / kUnitsPerBlock,
                          static_cast<float>(settingThickness()));
    }

    CCPoint snapEnd(CCPoint start, CCPoint end) {
        if (!settingAngleSnap()) return end;
        float len = dist(start, end);
        if (len < 0.01f) return end;
        auto d = end - start;
        float step = 15.f * kPi / 180.f;
        float ang = std::round(std::atan2(d.y, d.x) / step) * step;
        return start + CCPoint(std::cos(ang) * len, std::sin(ang) * len);
    }

    // =========================================================
    // Preview (drawn with square ends, so it matches the real object)
    // =========================================================

    void previewBar(CCPoint a, CCPoint b, ccColor4F color) {
        float len = dist(a, b);
        if (len < 0.01f) return;
        auto dir = (b - a) / len;
        float h = static_cast<float>(settingThickness()) * kUnitsPerBlock / 2.f;
        CCPoint n(-dir.y * h, dir.x * h);
        CCPoint verts[4] = { a + n, b + n, b - n, a - n };
        m_fields->m_preview->drawPolygon(verts, 4, color, 0.f, color);
    }

    void updatePreview() {
        auto preview = m_fields->m_preview;
        if (!preview) return;
        preview->clear();
        auto col = ccc4f(1.f, 1.f, 1.f, .55f);
        auto a = m_fields->m_start, b = m_fields->m_end;
        switch (m_fields->m_tool) {
            case Tool::Line:
                this->previewBar(a, b, col);
                break;
            case Tool::Brush: {
                auto& s = m_fields->m_stroke;
                for (size_t i = 1; i < s.size(); i++) this->previewBar(s[i - 1], s[i], col);
                break;
            }
            case Tool::Rect: {
                CCPoint v[4] = { a, CCPoint(b.x, a.y), b, CCPoint(a.x, b.y) };
                if (settingShapeFill()) preview->drawPolygon(v, 4, col, 0.f, col);
                else for (int i = 0; i < 4; i++) this->previewBar(v[i], v[(i + 1) % 4], col);
                break;
            }
            case Tool::Circle: {
                auto c = (a + b) / 2.f;
                float rx = std::abs(b.x - a.x) / 2.f, ry = std::abs(b.y - a.y) / 2.f;
                CCPoint v[40];
                for (int i = 0; i < 40; i++) {
                    float t = i * 2.f * kPi / 40.f;
                    v[i] = c + CCPoint(std::cos(t) * rx, std::sin(t) * ry);
                }
                preview->drawPolygon(v, 40, col, 0.f, col);
                break;
            }
            default: break;
        }
    }

    // =========================================================
    // Finishing a stroke
    // =========================================================

    void finishStroke() {
        auto a = m_fields->m_start, b = m_fields->m_end;
        switch (m_fields->m_tool) {
            case Tool::Line:
                this->placeSegment(a, b);
                break;
            case Tool::Brush: {
                auto& pts = m_fields->m_stroke;
                if (pts.size() < 2) break;
                std::vector<bool> keep(pts.size(), false);
                keep.front() = keep.back() = true;
                simplify(pts, 0, pts.size() - 1, static_cast<float>(settingBrushSmoothing()), keep);
                std::vector<CCPoint> out;
                for (size_t i = 0; i < pts.size(); i++) if (keep[i]) out.push_back(pts[i]);
                // overlap segments at the joints so corners have no gaps
                float half = static_cast<float>(settingThickness()) * kUnitsPerBlock / 2.f;
                for (size_t i = 1; i < out.size(); i++) {
                    float ea = (i > 1) ? half : 0.f;
                    float eb = (i + 1 < out.size()) ? half : 0.f;
                    this->placeSegment(out[i - 1], out[i], ea, eb);
                }
                break;
            }
            case Tool::Rect: {
                float w = std::abs(b.x - a.x), h = std::abs(b.y - a.y);
                if (w < 1.f || h < 1.f) break;
                if (settingShapeFill()) {
                    this->placeObject(kSquareObjectID, (a + b) / 2.f, 0.f, w / kUnitsPerBlock, h / kUnitsPerBlock);
                } else {
                    CCPoint v[4] = { a, CCPoint(b.x, a.y), b, CCPoint(a.x, b.y) };
                    float half = static_cast<float>(settingThickness()) * kUnitsPerBlock / 2.f;
                    for (int i = 0; i < 4; i++) this->placeSegment(v[i], v[(i + 1) % 4], half, half);
                }
                break;
            }
            case Tool::Circle: {
                float w = std::abs(b.x - a.x), h = std::abs(b.y - a.y);
                if (w < 1.f || h < 1.f) break;
                this->placeObject(kCircleObjectID, (a + b) / 2.f, 0.f, w / kUnitsPerBlock, h / kUnitsPerBlock);
                break;
            }
            default: break;
        }
    }

    // =========================================================
    // Reference image (editor only, never saved into the level)
    // =========================================================

    std::string levelKey() {
        auto level = m_editorLayer->m_level;
        std::string name = level ? std::string(level->m_levelName) : "unknown";
        return "ref-" + name;
    }

    void saveReference() {
        auto f = m_fields.self();
        if (!f->m_ref) {
            Mod::get()->setSavedValue<std::string>(levelKey(), "");
            return;
        }
        Mod::get()->setSavedValue<std::string>(levelKey(), fmt::format(
            "{}|{:.2f}|{:.2f}|{:.4f}|{}|{}",
            f->m_refPath, f->m_ref->getPositionX(), f->m_ref->getPositionY(),
            f->m_ref->getScale(), static_cast<int>(f->m_ref->getOpacity()), f->m_refShown ? 1 : 0
        ));
    }

    bool showReference(std::string const& path) {
        auto tex = CCTextureCache::sharedTextureCache()->addImage(path.c_str(), false);
        if (!tex) {
            this->notify("Could not load image");
            return false;
        }
        auto f = m_fields.self();
        if (f->m_ref) f->m_ref->removeFromParent();
        auto spr = CCSprite::createWithTexture(tex);
        spr->setID("reference-image"_spr);
        spr->setOpacity(128);
        // start centered on the current view
        auto winSize = CCDirector::get()->getWinSize();
        auto center = m_editorLayer->m_objectLayer->convertToNodeSpace(winSize / 2.f);
        spr->setPosition(center);
        float fit = (winSize.height * .7f) / std::max(1.f, spr->getContentSize().height);
        spr->setScale(fit / std::max(.01f, m_editorLayer->m_objectLayer->getScale()));
        m_editorLayer->m_objectLayer->addChild(spr, 9998);
        f->m_ref = spr;
        f->m_refPath = path;
        return true;
    }

    void loadSavedReference() {
        auto data = Mod::get()->getSavedValue<std::string>(levelKey(), "");
        if (data.empty()) return;
        auto parts = utils::string::split(data, "|");
        if (parts.size() < 6) return;
        if (!this->showReference(parts[0])) return;
        auto spr = m_fields->m_ref;
        spr->setPosition({ utils::numFromString<float>(parts[1]).unwrapOr(0.f),
                           utils::numFromString<float>(parts[2]).unwrapOr(0.f) });
        spr->setScale(utils::numFromString<float>(parts[3]).unwrapOr(1.f));
        spr->setOpacity(static_cast<GLubyte>(utils::numFromString<int>(parts[4]).unwrapOr(128)));
        m_fields->m_refShown = (parts[5] == "1");
    }

    void onPickReference(CCObject*) {
        WeakRef<EditorUI> self = this;
        async::spawn(
            utils::file::pick(utils::file::PickMode::OpenFile, utils::file::FilePickOptions {
                .filters = { utils::file::FilePickOptions::Filter {
                    .description = "Images",
                    .files = { "*.png", "*.jpg", "*.jpeg" },
                }}
            }),
            [self](utils::file::PickResult result) {
                auto ui = self.lock();
                if (!ui) return;
                if (result.isErr()) {
                    Notification::create("Could not open the file picker", NotificationIcon::Error)->show();
                    return;
                }
                auto picked = std::move(result).unwrap();
                if (!picked.has_value()) return;
                auto path = std::filesystem::path(picked->native()).string();
                auto editor = static_cast<DrawEditorUI*>(ui.data());
                if (editor->showReference(path)) {
                    editor->m_fields->m_refShown = true;
                    editor->saveReference();
                }
            }
        );
    }

    void onRefSmaller(CCObject*) {
        if (!m_fields->m_ref) return;
        m_fields->m_ref->setScale(m_fields->m_ref->getScale() / 1.1f);
        this->saveReference();
    }

    void onRefBigger(CCObject*) {
        if (!m_fields->m_ref) return;
        m_fields->m_ref->setScale(m_fields->m_ref->getScale() * 1.1f);
        this->saveReference();
    }

    void onRefLessOpaque(CCObject*) {
        if (!m_fields->m_ref) return;
        int o = std::max(20, static_cast<int>(m_fields->m_ref->getOpacity()) - 25);
        m_fields->m_ref->setOpacity(static_cast<GLubyte>(o));
        this->saveReference();
    }

    void onRefMoreOpaque(CCObject*) {
        if (!m_fields->m_ref) return;
        int o = std::min(255, static_cast<int>(m_fields->m_ref->getOpacity()) + 25);
        m_fields->m_ref->setOpacity(static_cast<GLubyte>(o));
        this->saveReference();
    }

    void onRefToggleVisible(CCObject*) {
        if (!m_fields->m_ref) return;
        m_fields->m_refShown = !m_fields->m_refShown;
        this->saveReference();
    }

    void onRefRemove(CCObject*) {
        if (!m_fields->m_ref) return;
        m_fields->m_ref->removeFromParent();
        m_fields->m_ref = nullptr;
        m_fields->m_refPath.clear();
        this->saveReference();
    }

    // =========================================================
    // Touch handling
    // =========================================================

    bool ccTouchBegan(CCTouch* touch, CCEvent* event) {
        if (!this->drawTabOpen()) return EditorUI::ccTouchBegan(touch, event);
        if (touch->getLocation().y < m_toolbarHeight) return EditorUI::ccTouchBegan(touch, event);

        auto f = m_fields.self();
        auto p = toLevel(touch);
        if (f->m_tool == Tool::MoveRef) {
            if (!f->m_ref) return EditorUI::ccTouchBegan(touch, event);
            f->m_refDragOffset = f->m_ref->getPosition() - p;
            f->m_dragging = true;
            return true;
        }
        f->m_dragging = true;
        f->m_start = p;
        f->m_end = p;
        f->m_stroke.clear();
        f->m_stroke.push_back(p);
        this->updatePreview();
        return true;
    }

    void ccTouchMoved(CCTouch* touch, CCEvent* event) {
        if (!m_fields->m_dragging) return EditorUI::ccTouchMoved(touch, event);
        auto f = m_fields.self();
        auto p = toLevel(touch);
        if (f->m_tool == Tool::MoveRef) {
            if (f->m_ref) f->m_ref->setPosition(p + f->m_refDragOffset);
            return;
        }
        if (f->m_tool == Tool::Line) p = this->snapEnd(f->m_start, p);
        f->m_end = p;
        if (f->m_tool == Tool::Brush && dist(f->m_stroke.back(), p) > 3.f) f->m_stroke.push_back(p);
        this->updatePreview();
    }

    void ccTouchEnded(CCTouch* touch, CCEvent* event) {
        if (!m_fields->m_dragging) return EditorUI::ccTouchEnded(touch, event);
        auto f = m_fields.self();
        f->m_dragging = false;
        if (f->m_preview) f->m_preview->clear();
        if (f->m_tool == Tool::MoveRef) {
            this->saveReference();
            return;
        }
        auto p = toLevel(touch);
        if (f->m_tool == Tool::Line) p = this->snapEnd(f->m_start, p);
        f->m_end = p;
        if (f->m_tool == Tool::Brush) f->m_stroke.push_back(p);
        this->finishStroke();
    }

    void ccTouchCancelled(CCTouch* touch, CCEvent* event) {
        if (!m_fields->m_dragging) return EditorUI::ccTouchCancelled(touch, event);
        m_fields->m_dragging = false;
        if (m_fields->m_preview) m_fields->m_preview->clear();
    }
};
