// SPDX-License-Identifier: GPL-3.0+
// Test device: a PL2303HX serial cable with a simulated Sony MDS-E12 on the other end.
#include "USB/usb-mdsdeck/usb-mdsdeck.h"
#include "USB/qemu-usb/qusb.h"
#include "USB/qemu-usb/USBinternal.h"
#include "USB/qemu-usb/desc.h"
#include "USB/USB.h"
#include "Counters.h"
#include "IconsPromptFont.h"
#include "common/Console.h"
#include <cstdlib>
#include <cstring>
#include <deque>
#include <initializer_list>
#include <string>

namespace usb_mdsdeck
{
	static const u8 dev_desc[] = {18, 1, 0x10, 0x01, 0, 0, 0, 64, 0x7B, 0x06, 0x03, 0x23, 0x00, 0x03, 1, 2, 0, 1};
	static const u8 cfg_desc[] = {9, 2, 39, 0, 1, 1, 0, 0x80, 50, 9, 4, 0, 0, 3, 0xFF, 0, 0, 0,
		7, 5, 0x81, 3, 10, 0, 1, 7, 5, 0x02, 2, 64, 0, 0, 7, 5, 0x83, 2, 64, 0, 0};
	static const USBDescStrings strs = {"", "Prolific Technology Inc.", "USB-Serial Controller"};
	static const char* const names[] = {"0;Projector Room Mix//1-4;Side A//5-8;Side B//", "Signal Check",
		"\xD0\xC6\xC3\xDE\xA8\xBD\xB8\xDA\xBA\x2D\xC0\xDE\x2D", "Caf\xE9 D\xE9j\xE0 Vu",
		"Expansion Bay Blues, Extended Version", "", "Null Modem", "Sixteen Letters!", "Lead-Out"};
	// PCSX2_DECK=stress: a 255-track disc with long titles. Until frame PCSX2_CALM the line loses and changes
	// bytes and the deck is switched off now and then; after that it behaves.
	static bool stress() { static const bool on = std::getenv("PCSX2_DECK") && !std::strcmp(std::getenv("PCSX2_DECK"), "stress"); return on; }
	static bool rough() { static const u32 calm = std::getenv("PCSX2_CALM") ? std::atoi(std::getenv("PCSX2_CALM")) : 0; return stress() && g_FrameCount < calm; }
	static u32 rnd(u32 n) { static u32 r = 12345; r = r * 1664525u + 1013904223u; return (r >> 8) % n; }
	static int tracks() { return stress() ? 255 : 8; }
	static const char* title(int i)
	{
		if (!stress()) return names[i];
		static std::string t[256];
		if (t[i].empty())
		{
			t[i] = fmt::format("{:03d}", i);
			const int len = i % 16 == 0 ? 16 * (1 + i / 32) : i % 11 == 0 ? 200 : 4 + i * 7 % 40;
			while (static_cast<int>(t[i].size()) < len) t[i] += i % 3 ? " Long Title" : " \xD0\xC6\xC3\xDE";
			t[i].resize(len);
		}
		return t[i].c_str();
	}

	struct State
	{
		USBDevice dev{};
		USBDesc desc{};
		USBDescDevice desc_dev{};
		bool line_ok = false;
		std::deque<std::pair<u32, u8>> tx; // (ms due, byte)
		std::string rx;
		u32 busy = 0, last = 0;
		u32 busyend = 0;
		bool remote = false, etime = false, disc = true;
		int mode = 0, trk = 1, sec = 0;
		u32 offat = 0, onat = 0;
	};

	static int length(int i) { return stress() ? 20 + i % 3 : 150 + i * 37 % 120; }
	static int total() { int n = 0; for (int i = 1; i <= tracks(); i++) n += length(i); return n + tracks() / 3; }
	static u32 now() { return static_cast<u32>(g_FrameCount * 1001ull / 60); }

	static void send(State* s, const u8* p, int n)
	{
		std::string h;
		for (int i = 0; i < n; i++)
		{
			s->busy = std::max(s->busy, now() + 5) + 1; // 9600 baud is about 1 byte per ms
			if (rough() && !rnd(400)) continue;
			s->tx.emplace_back(s->busy, rough() && !rnd(600) ? p[i] ^ (1 << rnd(8)) : p[i]);
			h += fmt::format("{:02X} ", p[i]);
		}
		Console.WriteLnFmt("DECK -> PS2: {}", h);
	}
	static void rep(State* s, std::initializer_list<int> d)
	{
		u8 p[32] = {0x6F, static_cast<u8>(d.size() + 5), 5, 0x47};
		int n = 4;
		for (int v : d)
			p[n++] = static_cast<u8>(v);
		p[n++] = 0xFF;
		send(s, p, n);
	}
	static void name(State* s, int first, int cont, const char* t, int trk)
	{
		const int l = static_cast<int>(std::strlen(t));
		if (!l)
			return rep(s, {0x20, first == 0x48 ? 0x85 : 0x86});
		for (int k = 0; k * 16 < l; k++)
		{
			u8 p[24] = {0x6F, 24, 5, 0x47, 0x20, static_cast<u8>(k ? cont : first), static_cast<u8>(k ? k + 1 : trk)};
			for (int i = 0; i < 16 && k * 16 + i < l; i++)
				p[7 + i] = t[k * 16 + i];
			p[23] = 0xFF;
			send(s, p, 24);
		}
	}
	static void play(State* s, int t)
	{
		s->trk = t; s->mode = 1; s->sec = 0; s->last = now();
		rep(s, {2, 1});
	}
	// PCSX2_DECK=blank, blank-notoc, blank-silent, blank-locked: a disc with no tracks. Sony's manual doesn't
	// say how the deck answers TOC DATA REQ for one, so these cover the likely answers.
	static const char* blank()
	{
		const char* how = std::getenv("PCSX2_DECK");
		return how && !std::strncmp(how, "blank", 5) ? how + 5 : nullptr;
	}
	static void blank_command(State* s, int a, int b)
	{
		const std::string how(blank());
		const int idle = how == "-silent" ? 15 : 0, rec = how == "-locked" ? 0 : 0x20;
		if (a == 7 || a == 0) return;
		if (a == 0x20 && b == 0x20) return rep(s, {0x20, 0x20, 0x20 | idle, 0x80 | rec, 1, 1, 0});
		if (a == 0x20 && b == 0x44)
		{
			if (how == "-silent") return;
			return how == "-notoc" ? rep(s, {0x20, 0x89}) : rep(s, {0x20, 0x60, 1, 1, 0, 0, 0, 0});
		}
		if (a == 0x20 && b == 0x48) return rep(s, {0x20, 0x85});
		if (a == 0x20 && b == 0x54 && rec && !idle) return rep(s, {0x20, 0x54, 1, 74, 43});
		if (a == 2 && b == 2) return rep(s, {2, 2});
		rep(s, {0x40, 3});
	}
	static void command(State* s, const u8* p, int n)
	{
		const int a = p[4], b = n > 6 ? p[5] : -1;
		if (a == 0x10)
		{
			s->remote = b == 3;
			// PCSX2_DECK=playing: the deck was playing track 3; forced to stop, it ignores title requests for 3 s
			if (const char* how = std::getenv("PCSX2_DECK"); how && s->remote && !std::strcmp(how, "playing"))
			{
				s->trk = 3;
				s->busyend = now() + 3000;
			}
			if (s->remote)
				s->mode = s->disc ? 0 : 3;
			return rep(s, {0x10, b});
		}
		if (!s->remote)
			return rep(s, {0x40, 3});
		if (s->disc && blank() && !(a == 2 && b == 0x40))
			return blank_command(s, a, b);
		if (a == 2)
		{
			if (b == 0x40) { s->disc = false; s->mode = 3; return rep(s, {2, 0x40}); }
			if (!s->disc) return rep(s, {0x40, 3});
			if (b == 1) return play(s, s->trk);
			if (b == 2) { s->mode = 0; return rep(s, {2, 2}); }
			if (b == 3 && s->mode) { s->mode = s->mode == 1 ? 2 : 1; s->last = now(); return rep(s, {2, 3}); }
			if (b == 0x15 && s->trk > 1) { s->trk--; s->sec = 0; }
			if (b == 0x16 && s->trk < tracks()) { s->trk++; s->sec = 0; }
			return;
		}
		if (a == 3 && b == 0x42 && n == 9) return s->disc && p[7] <= tracks() ? play(s, p[7]) : rep(s, {0x40, 3});
		if (a == 7) { s->etime = b == 0x10; return; }
		if (a != 0x20) return;
		if ((b == 0x48 || b == 0x4A) && now() < s->busyend) return;
		if (b == 0x20) return rep(s, {0x20, 0x20, (s->disc ? 0x20 : 0) | s->mode, s->disc ? 0xA0 : 0, 1, 1, s->trk});
		if (b == 0x45 && n == 9) return s->disc && p[7] <= tracks() ? rep(s, {0x20, 0x62, 1, 0, length(p[7]) / 60, length(p[7]) % 60}) : rep(s, {0x40, 3});
		if (b == 0x44) return s->disc ? rep(s, {0x20, 0x60, 1, 1, tracks(), total() / 60, total() % 60, 0}) : rep(s, {0x20, 0x89});
		if ((b == 0x48 || b == 0x4A) && s->mode) return rep(s, {0x40, 3});
		if (b == 0x48) return name(s, 0x48, 0x49, names[0], 1);
		if (b == 0x4A && p[6] <= tracks()) return name(s, 0x4A, 0x4B, title(p[6]), p[6]);
	}

	static void reset(USBDevice* dev)
	{
		State* s = USB_CONTAINER_OF(dev, State, dev);
		s->tx.clear(); s->rx.clear(); s->line_ok = false;
	}
	static void control(USBDevice* dev, USBPacket* p, int request, int value, int index, int length, u8* data)
	{
		State* s = USB_CONTAINER_OF(dev, State, dev);
		if (usb_desc_handle_control(dev, p, request, value, index, length, data) >= 0)
			return;
		Console.WriteLnFmt("PL2303 control {:04X} value {:04X} index {:04X} len {}", request, value, index, length);
		if (request == 0xC001) { data[0] = 0; p->actual_length = 1; }
		else if (request == 0x2120 && length == 7)
		{
			const u32 baud = data[0] | data[1] << 8 | data[2] << 16 | data[3] << 24;
			s->line_ok = baud == 9600 && !data[4] && !data[5] && data[6] == 8;
			Console.WriteLnFmt("PL2303 line: {} baud, {} data bits, parity {}, stop {}", baud, data[6], data[5], data[4]);
		}
		else if (request != 0x4001 && request != 0x2122)
			p->status = USB_RET_STALL;
	}
	static void data(USBDevice* dev, USBPacket* p)
	{
		State* s = USB_CONTAINER_OF(dev, State, dev);
		if (p->pid == USB_TOKEN_OUT && p->ep->nr == 2)
		{
			u8 b[64];
			const int n = std::min<int>(p->buffer_size, sizeof(b));
			usb_packet_copy(p, b, n);
			std::string h;
			for (int i = 0; i < n; i++) h += fmt::format("{:02X} ", b[i]);
			Console.WriteLnFmt("PS2 -> DECK: {}", h);
			// PCSX2_DECK=loop joins pins 2 and 3; PCSX2_DECK=off is a deck that's switched off
			const char* how = std::getenv("PCSX2_DECK");
			if (how && !std::strcmp(how, "loop")) return send(s, b, n);
			if (how && !std::strcmp(how, "off")) return;
			if (stress())
			{
				if (!s->offat) s->offat = g_FrameCount + 600 + rnd(1500);
				if (rough() && g_FrameCount >= s->offat && !s->onat)
				{
					s->onat = g_FrameCount + 60 + rnd(500);
					s->remote = s->etime = false; s->mode = 0;
					Console.WriteLn("DECK POWER OFF");
				}
				if (s->onat && g_FrameCount >= s->onat)
				{
					s->onat = 0; s->offat = 0; s->disc = true;
					Console.WriteLn("DECK POWER ON");
				}
				if (s->onat) return;
				if (!rough() && !s->disc) { s->disc = true; s->mode = 0; }
			}
			if (!s->line_ok) return; // wrong serial settings: a real deck would see garbage
			s->rx.append(reinterpret_cast<char*>(b), n);
			while (s->rx.size() >= 2)
			{
				const u8* r = reinterpret_cast<const u8*>(s->rx.data());
				const u8 len = r[1];
				if (r[0] != 0x7E || len < 6 || len > 32) { s->rx.erase(0, 1); continue; }
				if (s->rx.size() < len) break;
				if (r[2] == 5 && r[3] == 0x47 && r[len - 1] == 0xFF) command(s, r, len);
				s->rx.erase(0, len);
			}
		}
		else if (p->pid == USB_TOKEN_IN && p->ep->nr == 3)
		{
			if (stress() && s->mode == 1 && s->sec > 20) { s->sec = 0; if (s->trk < tracks()) s->trk++; else s->mode = 0; }
			if (s->mode == 1 && now() - s->last >= 1000)
			{
				s->last += 1000; s->sec++;
				if (s->etime && s->remote) rep(s, {0x20, 0x51, s->trk, 1, s->sec / 60, s->sec % 60});
			}
			u8 b[64];
			int n = 0;
			while (n < std::min<int>(p->buffer_size, 64) && !s->tx.empty() && s->tx.front().first <= now())
			{
				b[n++] = s->tx.front().second;
				s->tx.pop_front();
			}
			if (n) usb_packet_copy(p, b, n);
			else p->status = USB_RET_NAK;
		}
		else if (p->pid == USB_TOKEN_IN) p->status = USB_RET_NAK;
		else p->status = USB_RET_STALL;
	}
	// the deck itself carries on while the adapter is unplugged
	static State* s_kept = nullptr;
	static void copy_deck(State* to, const State* from)
	{
		to->remote = from->remote; to->etime = from->etime; to->disc = from->disc; to->mode = from->mode; to->trk = from->trk;
		to->sec = from->sec; to->last = from->last; to->busyend = from->busyend; to->offat = from->offat; to->onat = from->onat;
	}
	static void destroy(USBDevice* dev)
	{
		State* s = USB_CONTAINER_OF(dev, State, dev);
		if (!s_kept) s_kept = new State();
		copy_deck(s_kept, s);
		delete s;
	}

	USBDevice* MdsDeckDevice::CreateDevice(SettingsInterface& si, u32 port, u32 subtype) const
	{
		State* s = new State();
		if (s_kept) copy_deck(s, s_kept);
		s->dev.speed = USB_SPEED_FULL;
		s->desc.full = &s->desc_dev;
		s->desc.str = strs;
		if (usb_desc_parse_dev(dev_desc, sizeof(dev_desc), s->desc, s->desc_dev) < 0 ||
			usb_desc_parse_config(cfg_desc, sizeof(cfg_desc), s->desc_dev) < 0)
		{
			delete s;
			return nullptr;
		}
		s->dev.klass.handle_attach = usb_desc_attach;
		s->dev.klass.handle_reset = reset;
		s->dev.klass.handle_control = control;
		s->dev.klass.handle_data = data;
		s->dev.klass.unrealize = destroy;
		s->dev.klass.usb_desc = &s->desc;
		s->dev.klass.product_desc = strs[2];
		usb_desc_init(&s->dev);
		usb_ep_init(&s->dev);
		return &s->dev;
	}
	const char* MdsDeckDevice::Name() const { return "PL2303 + MDS-E12 (test)"; }
	const char* MdsDeckDevice::TypeName() const { return "mdsdeck"; }
	const char* MdsDeckDevice::IconName() const { return ICON_PF_PRINTER; }
}
