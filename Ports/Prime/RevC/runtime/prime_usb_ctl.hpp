/**
 * @file Ports/Prime/RevC/runtime/prime_usb_ctl.hpp
 * @brief Stage-3 FlintOS USB control task (FLS2 ping/info/reboot-to-BL/poweroff).
 */
#pragma once

namespace flint::prime_revc::usb_ctl {

void start();

}  // namespace flint::prime_revc::usb_ctl
