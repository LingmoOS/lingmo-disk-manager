// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "diskmanagerwindow.h"

#include "lingmo/files/volume_manager.h"
#include "globalmenu.h"

#include "base/event_loop.h"
#include "base/i18n.h"
#include "ui/about_dialog.h"
#include "ui/application.h"
#include "ui/button.h"
#include "ui/color_provider.h"
#include "ui/header_button.h"
#include "ui/label.h"
#include "ui/menu.h"
#include "ui/painter.h"
#include "ui/progress_bar.h"
#include "ui/scroll_view.h"
#include "ui/sidebar.h"
#include "ui/theme.h"
#include "ui/view.h"
#include "ui/window.h"
#include "ui/window_header.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

using Lingmo::I18n::tr;

namespace disk {

namespace {

constexpr double kHeaderHeight = 46;
constexpr double kSidebarWidth = 200;
constexpr double kSideMargin = 28;
constexpr double kCardSpacing = 14;

// Formats a byte count for a capacity line, as "1.2 GB".
std::string formatSize(uint64_t bytes)
{
    const char* units[] = {"B", "KB", "MB", "GB", "TB", "PB"};
    double value = double(bytes);
    int unit = 0;
    while (value >= 1000 && unit < 5) {
        value /= 1000;
        ++unit;
    }
    char buffer[32];
    if (unit == 0)
        std::snprintf(buffer, sizeof(buffer), "%llu B", (unsigned long long)bytes);
    else
        std::snprintf(buffer, sizeof(buffer), "%.1f %s", value, units[unit]);
    return buffer;
}

// A percentage, as "28.8%".
std::string formatPercent(double ratio)
{
    char buffer[16];
    std::snprintf(buffer, sizeof(buffer), "%.1f%%", ratio * 100.0);
    return buffer;
}

// A white rounded card with a soft shadow: the surface every disk stat sits on.
class Card : public Lingmo::ui::View
{
public:
    Card() = default;

protected:
    void paint(Lingmo::ui::Painter& painter) override
    {
        const Lingmo::ui::Theme& theme = Lingmo::ui::Theme::current();
        const Lingmo::ui::RectF rect = localRect();
        const double radius = theme.bigRadius;
        // A card is white on a near-white page; its edge is a soft shadow, not
        // a heavy outline.
        painter.drawOuterShadow(rect, radius, 8, Lingmo::ui::Color{0, 0, 0, theme.darkMode ? 30 : 18}, {0, 2},
                                Lingmo::ui::Corners::Circular);
        painter.fillRoundedRect(rect, radius, theme.darkMode ? Lingmo::ui::color(Lingmo::ui::ColorId::SecondBackground)
                                                             : Lingmo::ui::Color{255, 255, 255, 255});
    }
};

// The hero card: the selected disk's icon, name, mount, a capacity bar and the
// used/total figures, with the percentage right-aligned.
class HeroDiskCard : public Card
{
public:
    HeroDiskCard()
    {
        m_icon = addChild<Lingmo::ui::Label>("💽");
        m_icon->setFontSize(34);
        m_name = addChild<Lingmo::ui::Label>();
        m_name->setFontSize(Lingmo::ui::Theme::current().fontSize() + 2);
        m_name->setWeight(600);
        m_name->setColor(Lingmo::ui::ColorId::Text);
        m_device = addChild<Lingmo::ui::Label>();
        m_device->setFontSize(Lingmo::ui::Theme::current().smallFontSize());
        m_device->setColor(Lingmo::ui::ColorId::DisabledText);
        m_statusDot = addChild<Lingmo::ui::Label>("●");
        m_statusDot->setFontSize(10);
        m_statusText = addChild<Lingmo::ui::Label>();
        m_statusText->setFontSize(Lingmo::ui::Theme::current().smallFontSize());
        m_statusText->setColor(Lingmo::ui::ColorId::DisabledText);
        m_bar = addChild<Lingmo::ui::ProgressBar>();
        m_usedLabel = addChild<Lingmo::ui::Label>();
        m_usedLabel->setFontSize(Lingmo::ui::Theme::current().smallFontSize());
        m_usedLabel->setColor(Lingmo::ui::ColorId::DisabledText);
        m_percent = addChild<Lingmo::ui::Label>();
        m_percent->setFontSize(Lingmo::ui::Theme::current().fontSize());
        m_percent->setWeight(600);
        m_percent->setColor(Lingmo::ui::ColorId::Text);
        m_percent->setTextAlignment(Lingmo::ui::Label::TextAlignment::Right);
    }

    void setDisk(const Disk& disk)
    {
        m_name->setText(disk.name.empty() ? disk.device : disk.name);
        m_device->setText(disk.device);
        m_statusText->setText(disk.system ? tr("Running normally") : tr("Ready"));
        double ratio = 0;
        uint64_t used = 0, size = 0;
        if (disk.size > 0 && !disk.mounts.empty()) {
            const Mount& mount = disk.mounts.front();
            used = mount.used;
            size = mount.size;
            ratio = size > 0 ? double(used) / double(size) : 0;
        } else if (disk.size > 0) {
            size = disk.size;
        }
        m_bar->setValue(ratio);
        m_usedLabel->setText(size > 0 ? formatSize(used) + tr(" used / ") + formatSize(size)
                                      : formatSize(used) + tr(" used"));
        m_percent->setText(formatPercent(ratio));
    }

    Lingmo::ui::SizeF sizeHint() const override { return {0, 140}; }

protected:
    void layout() override
    {
        const Lingmo::ui::RectF rect = localRect();
        const double pad = 20;
        const double iconW = 52;
        m_icon->setGeometry({pad, pad, iconW, iconW});

        const double tx = pad + iconW + 16;
        const double right = rect.width - pad;
        const double textW = right - tx;

        // Row 1: name (left) and percent (right), vertically centred on the icon.
        const double row1Y = pad;
        const Lingmo::ui::SizeF nameHint = m_name->sizeHint();
        const Lingmo::ui::SizeF pctHint = m_percent->sizeHint();
        m_percent->setGeometry({right - pctHint.width, row1Y, pctHint.width, nameHint.height});
        m_name->setGeometry({tx, row1Y, std::max(0.0, right - pctHint.width - 8 - tx), nameHint.height});

        // Row 2: device under the name.
        m_device->setGeometry({tx, row1Y + nameHint.height + 2, textW, m_device->sizeHint().height});

        // The capacity bar spans the card width, above the used label.
        const double barY = rect.height - pad - 40;
        m_bar->setGeometry({pad, barY, rect.width - 2 * pad, 6});

        // Used / total on the left, status on the right, on one row under the bar.
        const double bottomY = barY + 6 + 10;
        m_usedLabel->setGeometry({pad, bottomY, rect.width - 2 * pad - 140, 16});
        m_statusDot->setGeometry({rect.width - pad - 120, bottomY, 14, 16});
        m_statusText->setGeometry({rect.width - pad - 106, bottomY, 100, 16});
    }

private:
    Lingmo::ui::Label* m_icon;
    Lingmo::ui::Label* m_name;
    Lingmo::ui::Label* m_device;
    Lingmo::ui::Label* m_statusDot;
    Lingmo::ui::Label* m_statusText;
    Lingmo::ui::ProgressBar* m_bar;
    Lingmo::ui::Label* m_usedLabel;
    Lingmo::ui::Label* m_percent;
};

// One row in the disk list: icon, name, a mini capacity bar and percentage,
// with a trailing chevron.
class DiskRowCard : public Card
{
public:
    DiskRowCard()
    {
        m_icon = addChild<Lingmo::ui::Label>("💽");
        m_icon->setFontSize(22);
        m_name = addChild<Lingmo::ui::Label>();
        m_name->setFontSize(Lingmo::ui::Theme::current().fontSize());
        m_name->setColor(Lingmo::ui::ColorId::Text);
        m_sub = addChild<Lingmo::ui::Label>();
        m_sub->setFontSize(Lingmo::ui::Theme::current().smallFontSize());
        m_sub->setColor(Lingmo::ui::ColorId::DisabledText);
        m_bar = addChild<Lingmo::ui::ProgressBar>();
        m_percent = addChild<Lingmo::ui::Label>();
        m_percent->setFontSize(Lingmo::ui::Theme::current().fontSize());
        m_percent->setColor(Lingmo::ui::ColorId::Text);
        m_chevron = addChild<Lingmo::ui::Label>("›");
        m_chevron->setFontSize(18);
        m_chevron->setColor(Lingmo::ui::ColorId::DisabledText);
    }

    void setDisk(const Disk& disk)
    {
        m_name->setText(disk.name.empty() ? disk.device : disk.name);
        m_sub->setText(disk.system ? tr("System disk") : tr("Volume"));
        double ratio = 0;
        if (disk.size > 0 && !disk.mounts.empty()) {
            const Mount& mount = disk.mounts.front();
            ratio = mount.size > 0 ? double(mount.used) / double(mount.size) : 0;
        }
        m_bar->setValue(ratio);
        m_percent->setText(formatPercent(ratio));
    }

    std::function<void()> onActivated;

    Lingmo::ui::SizeF sizeHint() const override { return {0, 64}; }
    bool acceptsPointer() const override { return true; }

protected:
    void layout() override
    {
        const Lingmo::ui::RectF rect = localRect();
        const double pad = 16;
        const double iconW = 32;
        m_icon->setGeometry({pad, (rect.height - iconW) / 2, iconW, iconW});

        const double tx = pad + iconW + 12;
        const double right = rect.width - pad;
        const Lingmo::ui::SizeF pctHint = m_percent->sizeHint();
        m_percent->setGeometry({right - pctHint.width - 8, 12, pctHint.width, 18});
        m_chevron->setGeometry({right - 16, (rect.height - 20) / 2, 16, 20});

        const double textW = std::max(0.0, right - pctHint.width - 40 - tx);
        m_name->setGeometry({tx, 12, textW, m_name->sizeHint().height});
        m_sub->setGeometry({tx, 34, textW, 16});

        m_bar->setGeometry({tx, 50, textW, 4});
    }

    void pointerRelease(const Lingmo::ui::PointerEvent& event) override
    {
        if (localRect().contains(event.position) && event.button == Lingmo::ui::MouseButton::Left && onActivated)
            onActivated();
    }

private:
    Lingmo::ui::Label* m_icon;
    Lingmo::ui::Label* m_name;
    Lingmo::ui::Label* m_sub;
    Lingmo::ui::ProgressBar* m_bar;
    Lingmo::ui::Label* m_percent;
    Lingmo::ui::Label* m_chevron;
};

// The health status card: a green check, a headline and a detail affordance.
class HealthCard : public Card
{
public:
    HealthCard()
    {
        m_check = addChild<Lingmo::ui::Label>("✓");
        m_check->setFontSize(18);
        m_title = addChild<Lingmo::ui::Label>(tr("Disk health is good"));
        m_title->setFontSize(Lingmo::ui::Theme::current().fontSize());
        m_title->setWeight(600);
        m_title->setColor(Lingmo::ui::ColorId::Text);
        m_sub = addChild<Lingmo::ui::Label>(tr("No issues were found."));
        m_sub->setFontSize(Lingmo::ui::Theme::current().smallFontSize());
        m_sub->setColor(Lingmo::ui::ColorId::DisabledText);
        m_detail = addChild<Lingmo::ui::Label>(tr("Details") + std::string(" ›"));
        m_detail->setFontSize(Lingmo::ui::Theme::current().smallFontSize());
        m_detail->setColor(Lingmo::ui::ColorId::Text);
    }

    Lingmo::ui::SizeF sizeHint() const override { return {0, 64}; }

protected:
    void layout() override
    {
        const Lingmo::ui::RectF rect = localRect();
        const double pad = 16;
        m_check->setGeometry({pad, (rect.height - 24) / 2, 24, 24});
        const double tx = pad + 34;
        m_title->setGeometry({tx, 14, rect.width - tx - pad - 80, 18});
        m_sub->setGeometry({tx, 36, rect.width - tx - pad - 80, 16});
        m_detail->setGeometry({rect.width - pad - 80, 22, 72, 20});
    }

private:
    Lingmo::ui::Label* m_check;
    Lingmo::ui::Label* m_title;
    Lingmo::ui::Label* m_sub;
    Lingmo::ui::Label* m_detail;
};

// The scrolled content of the detail pane: stacks the hero card, the section
// heading, the disk rows and the health card in one column, reporting the full
// height so the ScrollView knows how far it scrolls.
class DetailContent : public Lingmo::ui::View
{
public:
    DetailContent() = default;

    double heightForWidth(double width) const override
    {
        double y = kSideMargin;
        for (const auto& child : children())
            y += itemHeight(*child) + kCardSpacing;
        return y + kSideMargin;
    }

protected:
    void layout() override
    {
        const double width = geometry().width;
        const double inner = std::max(0.0, width - 2 * kSideMargin);
        double y = kSideMargin;
        for (const auto& child : children()) {
            const double h = itemHeight(*child);
            child->setGeometry({kSideMargin, y, inner, h});
            y += h + kCardSpacing;
        }
    }

private:
    static double itemHeight(const Lingmo::ui::View& child)
    {
        if (dynamic_cast<const Card*>(&child))
            return child.sizeHint().height;
        return 24; // a section heading label
    }
};

// The header's content: the menu fallback on the right.
class HeaderContent : public Lingmo::ui::View
{
public:
    HeaderContent()
    {
        menu = addChild<Lingmo::ui::HeaderButton>("menu", 32);
        menu->setName("menu-button");
    }

    Lingmo::ui::HeaderButton* menu;

protected:
    void layout() override
    {
        const double height = geometry().height;
        const double right = geometry().width - 8;
        if (menu->isVisible())
            menu->setGeometry({right - 32, (height - 32) / 2, 32, 32});
    }
};

// The root: header across the top, then the sidebar and card content columns.
class DiskRoot : public Lingmo::ui::View
{
public:
    DiskRoot(DiskManagerWindow& owner, Lingmo::ui::WindowHeader* header)
        : m_owner(owner)
        , m_header(header)
    {
        setName("disk-root");
    }

protected:
    void layout() override
    {
        const Lingmo::ui::RectF rect = localRect();
        m_header->setGeometry({0, 0, rect.width, kHeaderHeight});
        if (Lingmo::ui::Window* surface = window())
            surface->setBackgroundBlur(rect, Lingmo::ui::Theme::current().windowRadius);
        m_owner.layoutContent({0, 0, rect.width, rect.height});
    }

    void paint(Lingmo::ui::Painter& painter) override
    {
        const Lingmo::ui::RectF rect = localRect();
        const Lingmo::ui::Theme& theme = Lingmo::ui::Theme::current();
        const double side = std::min(kSidebarWidth, rect.width);
        // Left sidebar + right content plane, both full-height so the
        // translucent header overlays them instead of becoming a separate
        // band. macOS 27: flat light sidebar, near-white content, a hairline.
        painter.fillRect({side, 0, rect.width - side, rect.height}, theme.background);
        painter.fillRect({0, 0, side, rect.height}, theme.secondBackground);
        painter.fillRect({side, 0, 1, rect.height}, theme.text.withAlpha(0.08));
    }

private:
    DiskManagerWindow& m_owner;
    Lingmo::ui::WindowHeader* m_header;
};

} // namespace

DiskManagerWindow::DiskManagerWindow()
    : m_volumes(std::make_unique<Lingmo::Files::VolumeManager>())
    , m_model(std::make_unique<DiskModel>(*m_volumes))
    , m_window(std::make_unique<Lingmo::ui::Window>())
{
    m_window->setTitle(tr("Disk Manager"));
    m_window->setRestoresSize("diskManager");
    m_window->setMinimumSize({760, 540});
    m_window->resize({980, 620});

    m_about = std::make_unique<Lingmo::ui::AboutDialog>(m_window.get());
    m_about->setName(tr("Disk Manager"));
    m_about->setIconSource("lingmo-disk-manager");
    m_about->setDescription(tr("Drives, volumes and their capacity."));

    m_menu = std::make_unique<GlobalMenu>(Lingmo::ui::Application::instance()->sessionBus(), [this](int32_t id) {
        if (id == 4) { // About
            showAbout();
        } else if (id == 2) { // Quit
            Lingmo::ui::Application::instance()->quit();
        }
    });

    auto header = std::make_unique<Lingmo::ui::WindowHeader>(kHeaderHeight);
    header->setMinimizeVisible(true);
    header->setMaximizeVisible(true);
    header->setCloseVisible(true);
    header->setButtonMargin(4);
    header->setButtonsCentered(true);
    m_header = header.get();
    auto headerContent = std::make_unique<HeaderContent>();
    m_menuButton = headerContent->menu;
    m_menuButton->onClicked = [this] { showMenu(); };
    header->setContentView(std::move(headerContent));

    auto root = std::make_unique<DiskRoot>(*this, m_header);
    m_root = root.get();
    root->addChild(std::move(header));

    m_appTitle = root->addChild<Lingmo::ui::Label>(tr("Disks"));
    m_appTitle->setVerticallyCentered(true);
    m_appTitle->setFontSize(Lingmo::ui::Theme::current().fontSize() + 2);
    m_appTitle->setWeight(600);

    m_sidebar = root->addChild<Lingmo::ui::SidebarList>();
    m_sidebar->onActivated = [this](const std::string& id) { selectDisk(id); };

    m_detail = root->addChild<Lingmo::ui::ScrollView>();
    m_detail->setName("disk-detail");
    m_detail->setScrollDirections(false, true);

    m_window->setContentView(std::move(root));

    const Lingmo::ui::Theme& theme = Lingmo::ui::Theme::current();
    const bool glass = m_window->backgroundGlassAvailable();
    m_window->setBackgroundColor(glass ? Lingmo::ui::Color{0, 0, 0, 0} : theme.background);
    if (glass) {
        Lingmo::ui::GlassMaterial material;
        material.blurSigma = 20;
        if (theme.darkMode) {
            material.tintRed = 0.18;
            material.tintGreen = 0.18;
            material.tintBlue = 0.20;
        }
        m_window->setBackgroundGlass(material);
    } else {
        m_window->setBackgroundGlass(std::nullopt);
    }
    m_window->setBackgroundBlur({0, 0, kSidebarWidth, 620}, theme.windowRadius);

    m_window->onCloseRequested = [this] {
        Lingmo::base::EventLoop::current()->post([this] { Lingmo::ui::Application::instance()->quit(); });
    };

    m_menuSubscription = m_menu->availabilityChanged.connect([this](bool available) {
        m_menuButton->setVisible(!available);
        m_header->requestLayout();
    });
    m_menuButton->setVisible(!m_menu->available());

    m_modelSubscription = m_model->changed.connect([this] {
        rebuildSidebar();
        refreshDetail();
    });
    rebuildSidebar();
}

DiskManagerWindow::~DiskManagerWindow() = default;

void DiskManagerWindow::show()
{
    m_window->show();
}

void DiskManagerWindow::showAbout()
{
    m_about->show();
}

void DiskManagerWindow::selectDisk(const std::string& id)
{
    m_current = id;
    m_sidebar->setCurrent(id);
    refreshDetail();
}

void DiskManagerWindow::rebuildSidebar()
{
    std::vector<Lingmo::ui::SidebarList::Entry> entries;
    for (const Disk& disk : m_model->disks()) {
        Lingmo::ui::SidebarList::Entry entry;
        entry.id = disk.id;
        entry.title = disk.name.empty() ? disk.device : disk.name;
        entry.icon = disk.icon.empty() ? "drive-harddisk" : disk.icon;
        entries.push_back(std::move(entry));
    }
    m_sidebar->setEntries(std::move(entries));
    if (m_current.empty() && !m_model->disks().empty())
        m_current = m_model->disks().front().id;
    if (!m_current.empty())
        m_sidebar->setCurrent(m_current);
    refreshDetail();
}

void DiskManagerWindow::refreshDetail()
{
    auto content = std::make_unique<DetailContent>();

    const std::vector<Disk>& disks = m_model->disks();
    if (disks.empty()) {
        auto* empty = content->addChild<Lingmo::ui::Label>(tr("No disks found."));
        empty->setColor(Lingmo::ui::ColorId::DisabledText);
    } else {
        // The hero card for the currently selected disk.
        const Disk* selected = m_model->disk(m_current);
        if (!selected)
            selected = &disks.front();
        auto* hero = content->addChild<HeroDiskCard>();
        hero->setDisk(*selected);

        // A section heading above the disk list.
        auto* heading = content->addChild<Lingmo::ui::Label>(tr("Disks"));
        heading->setFontSize(Lingmo::ui::Theme::current().fontSize());
        heading->setWeight(600);
        heading->setColor(Lingmo::ui::ColorId::Text);

        // The list of disk rows.
        for (const Disk& disk : disks) {
            auto* row = content->addChild<DiskRowCard>();
            row->setDisk(disk);
            row->onActivated = [this, id = disk.id] { selectDisk(id); };
        }

        // The health status card.
        content->addChild<HealthCard>();
    }

    m_detail->setContentView(std::move(content));
    m_root->requestLayout();
}

void DiskManagerWindow::showMenu()
{
    m_localMenu = std::make_unique<Lingmo::ui::Menu>();
    Lingmo::ui::Menu& menu = *m_localMenu;
    menu.addItem(tr("Quit"), [] { Lingmo::ui::Application::instance()->quit(); });
    menu.addSeparator();
    Lingmo::ui::Menu* help = menu.addSubmenu(tr("Help"));
    help->addItem(tr("About Disk Manager"), [this] { showAbout(); });
    menu.popupFor(m_menuButton, 4);
}

void DiskManagerWindow::layoutContent(const Lingmo::ui::RectF& area)
{
    // The app title sits at the top of the sidebar, inside the header band;
    // the list and the detail content begin below the translucent header.
    m_appTitle->setGeometry({20, 0, kSidebarWidth - 40, kHeaderHeight});
    m_sidebar->setGeometry({0, kHeaderHeight, kSidebarWidth, std::max(0.0, area.height - kHeaderHeight)});
    m_detail->setGeometry({kSidebarWidth, kHeaderHeight, std::max(0.0, area.width - kSidebarWidth),
                           std::max(0.0, area.height - kHeaderHeight)});
}

} // namespace disk
