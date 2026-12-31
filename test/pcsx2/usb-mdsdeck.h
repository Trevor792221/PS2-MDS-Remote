// SPDX-License-Identifier: GPL-3.0+
#pragma once
#include "USB/deviceproxy.h"
namespace usb_mdsdeck
{
	class MdsDeckDevice final : public DeviceProxy
	{
	public:
		USBDevice* CreateDevice(SettingsInterface& si, u32 port, u32 subtype) const override;
		const char* Name() const override;
		const char* TypeName() const override;
		const char* IconName() const override;
	};
}
