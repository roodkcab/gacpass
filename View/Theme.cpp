#include "Theme.h"
#include <fstream>
#include <stdexcept>

using namespace view;

namespace
{
	const Palette Dark
	{
		true,
		0x090a0c, 0x111317, 0x16191e, 0x0d0f12, 0x1f232a, 0x262b33,
		0xf4f6f8, 0xd5dae1, 0x0b0d10, 0x969fac,
		0x6fb4ff, 0x4f8fff, 0x7de8d0, 0xff8089,
		0x7fbcff, 0x7de8d0,
		{
			{ 0x213651, 0xb7dbff }, { 0x143e2e, 0xa9e8cb }, { 0x4e2a24, 0xffc6ba }, { 0x3a2f4d, 0xdfcdff },
			{ 0x023e40, 0x9be7eb }, { 0x423310, 0xeed49f }, { 0x482a3e, 0xfac5e7 }, { 0x2c3b1c, 0xc7e2ae },
		},
	};

	const Palette Light
	{
		false,
		0xeceef1, 0xffffff, 0xffffff, 0xf6f7f9, 0xeff1f4, 0xdfe3e8,
		0x0d1014, 0x2b323c, 0xffffff, 0x5b6472,
		0x0b5fd8, 0x1d6bf0, 0x12b596, 0xc2263b,
		0x0b5fd8, 0x00765c,
		{
			{ 0xd9eaff, 0x234e82 }, { 0xd3f0e2, 0x005d3f }, { 0xffe0da, 0x7a342b }, { 0xebe3fc, 0x563e7b },
			{ 0xceeff1, 0x005c62 }, { 0xf3e7ce, 0x664700 }, { 0xf9dfef, 0x70355e }, { 0xe0edd5, 0x3a5713 },
		},
	};
}

Color view::Mix(const Color& from, const Color& to, double t)
{
	Color c;
	c.r = from.r + (to.r - from.r) * t;
	c.g = from.g + (to.g - from.g) * t;
	c.b = from.b + (to.b - from.b) * t;
	c.a = from.a + (to.a - from.a) * t;
	return c;
}

const Palette& view::GetPalette(bool dark)
{
	return dark ? Dark : Light;
}

bool view::LoadDarkTheme(const std::filesystem::path& dataDir)
{
	std::string name;
	std::ifstream(dataDir / "theme") >> name;
	return name != "light";
}

void view::SaveDarkTheme(const std::filesystem::path& dataDir, bool dark)
{
	std::ofstream file(dataDir / "theme");
	file << (dark ? "dark" : "light") << std::endl;
	if (!file) throw std::runtime_error("Cannot write the theme file.");
}
