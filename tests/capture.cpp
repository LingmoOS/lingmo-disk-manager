// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Headless preview: renders the disk manager with a mock disk list and writes
// PNGs. UDisks2 needs the system bus, which is absent headless, so the test
// injects a plausible set of disks to show the card layout.

#include "diskmanagerwindow.h"

#include "ui/application.h"
#include "ui/test_input.h"
#include "ui/theme.h"

#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

static std::vector<disk::Disk> mockDisks()
{
    disk::Disk system;
    system.id = "/org/freedesktop/UDisks2/block_devices/nvme0n1p2";
    system.name = "System Disk";
    system.device = "nvme0n1p2";
    system.icon = "drive-harddisk";
    system.system = true;
    system.filesystem = true;
    system.size = 237400000000ULL;
    disk::Mount sysMount;
    sysMount.path = "/";
    sysMount.size = 237400000000ULL;
    sysMount.used = 68400000000ULL;
    system.mounts.push_back(sysMount);
    system.mountPoints.push_back("/");

    disk::Disk data;
    data.id = "/org/freedesktop/UDisks2/block_devices/sda1";
    data.name = "Data Disk";
    data.device = "sda1";
    data.icon = "drive-harddisk";
    data.filesystem = true;
    data.size = 500000000000ULL;
    disk::Mount dataMount;
    dataMount.path = "/mnt/data";
    dataMount.size = 500000000000ULL;
    dataMount.used = 306000000000ULL;
    data.mounts.push_back(dataMount);
    data.mountPoints.push_back("/mnt/data");

    disk::Disk usb;
    usb.id = "/org/freedesktop/UDisks2/block_devices/sdb1";
    usb.name = "USB Drive";
    usb.device = "sdb1";
    usb.icon = "drive-removable-media";
    usb.removable = true;
    usb.filesystem = true;
    usb.size = 16000000000ULL;
    disk::Mount usbMount;
    usbMount.path = "/media/usb";
    usbMount.size = 16000000000ULL;
    usbMount.used = 1970000000ULL;
    usb.mounts.push_back(usbMount);
    usb.mountPoints.push_back("/media/usb");

    return {system, data, usb};
}

int main(int argc, char** argv)
{
    if (argc < 2)
        return 1;
    const std::string outDir = argv[1];
    std::filesystem::create_directories(outDir);

    Lingmo::ui::Application app(argc, argv, Lingmo::ui::Application::Platform::Headless);
    Lingmo::ui::TestInput::setGlassAvailable(true);
    Lingmo::ui::Theme::setCurrent(Lingmo::ui::Theme::light());

    disk::DiskManagerWindow window;
    window.setDisksForTesting(mockDisks());
    window.window().setScale(1.0);
    window.show();

    auto& w = window.window();
    for (int i = 0; i < 4; ++i)
        w.grab();
    if (!w.grab().savePng(outDir + "/disk-manager-light.png"))
        return 2;

    Lingmo::ui::Theme::setCurrent(Lingmo::ui::Theme::dark());
    disk::DiskManagerWindow dark;
    dark.setDisksForTesting(mockDisks());
    dark.window().setScale(1.0);
    dark.show();
    auto& dw = dark.window();
    for (int i = 0; i < 4; ++i)
        dw.grab();
    if (!dw.grab().savePng(outDir + "/disk-manager-dark.png"))
        return 3;

    return 0;
}
