/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <cstdint>
#include <string>

namespace platform {

struct HdmiOutputInfo {
    std::string device_path;
    int64_t connector_id{-1};
};

bool find_connected_hdmi(HdmiOutputInfo& output, std::string& error);

} // namespace platform
