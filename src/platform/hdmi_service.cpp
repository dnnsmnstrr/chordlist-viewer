/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#include "hdmi_service.h"

#include <filesystem>
#include <fstream>
#include <string>

#ifndef USE_DESKTOP
#define USE_DESKTOP 0
#endif

#ifndef APP_ENABLE_HDMI_PRESENTER
#define APP_ENABLE_HDMI_PRESENTER 0
#endif

#if APP_ENABLE_HDMI_PRESENTER && !USE_DESKTOP
#include <fcntl.h>
#include <xf86drm.h>
#include <xf86drmMode.h>
#include <unistd.h>
#endif

namespace platform {

bool find_connected_hdmi(HdmiOutputInfo& output, std::string& error) {
#if APP_ENABLE_HDMI_PRESENTER && !USE_DESKTOP
    std::error_code fs_error;
    const std::filesystem::path drm_root{ "/sys/class/drm" };
    for (std::filesystem::directory_iterator it(drm_root, fs_error), end;
         !fs_error && it != end;
         it.increment(fs_error)) {
        const auto connector_name = it->path().filename().string();
        const auto dash = connector_name.find('-');
        if (connector_name.rfind("card", 0) != 0 || dash == std::string::npos ||
            (connector_name.find("-HDMI-A-") == std::string::npos &&
             connector_name.find("-HDMI-B-") == std::string::npos)) {
            continue;
        }

        std::ifstream status_file(it->path() / "status");
        std::string status;
        if (!status_file || !std::getline(status_file, status) || status != "connected") continue;

        const auto device_path = std::string("/dev/dri/") + connector_name.substr(0, dash);
        const int fd = open(device_path.c_str(), O_RDWR | O_CLOEXEC);
        if (fd < 0) continue;

        drmModeRes* resources = drmModeGetResources(fd);
        if (!resources) {
            close(fd);
            continue;
        }

        bool found = false;
        for (int i = 0; i < resources->count_connectors && !found; ++i) {
            drmModeConnector* connector = drmModeGetConnector(fd, resources->connectors[i]);
            if (!connector) continue;
            const bool is_hdmi = connector->connector_type == DRM_MODE_CONNECTOR_HDMIA ||
                                 connector->connector_type == DRM_MODE_CONNECTOR_HDMIB;
            if (is_hdmi && connector->connection == DRM_MODE_CONNECTED) {
                output.device_path = device_path;
                output.connector_id = connector->connector_id;
                found = true;
            }
            drmModeFreeConnector(connector);
        }

        drmModeFreeResources(resources);
        close(fd);
        if (found) return true;
    }
    error = fs_error ? "Unable to scan DRM connectors: " + fs_error.message()
                     : "No connected HDMI connector found";
    return false;
#else
    error = "HDMI presentation is available only in the CardputerZero device build";
    return false;
#endif
}

} // namespace platform
