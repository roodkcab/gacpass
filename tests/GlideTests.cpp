#include "Test.h"
#include "Utf8.h"
#include "View/Glide.h"
#include "VlppGlrParser.h"
#include <cmath>
#include <fstream>

using namespace vl;
using namespace vl::glr::json;
using view::Glide;

namespace
{
	Ptr<JsonNode> Get(Ptr<JsonNode> object, const wchar_t* name)
	{
		for (auto field : object.Cast<JsonObject>()->fields)
		{
			if (field->name.value == name) return field->value;
		}
		throw std::runtime_error("missing field " + ToUtf8(name));
	}

	double Number(Ptr<JsonNode> node)
	{
		return wtof(node.Cast<JsonNumber>()->content.value);
	}

	void CheckNear(double actual, double expected, double tolerance, const std::string& what)
	{
		if (std::abs(actual - expected) <= tolerance) return;
		std::ostringstream message;
		message << what << ": " << actual << ", expected " << expected;
		throw std::runtime_error(message.str());
	}

	Glide Start(double limit, double position)
	{
		Glide glide;
		glide.SetLimit(limit);
		glide.Jump(position);
		return glide;
	}

	// 14 格、每格 80 像素，最后一格在 624 毫秒
	Glide Flick(double limit, double position)
	{
		auto glide = Start(limit, position);
		for (int i = 0; i < 14; i++) glide.Scroll(80, i * 48, Glide::Source::Wheel);
		return glide;
	}
}

// 定稿原型生成的 7 组轨迹
TEST(Reference_trajectories)
{
	std::ifstream file(REFERENCE_PATH);
	std::string text(std::istreambuf_iterator<char>(file), {});
	glr::json::Parser parser;
	auto root = JsonParse(FromUtf8(text), parser);
	double limit = Number(Get(root, L"limit"));
	int frame = static_cast<int>(Number(Get(root, L"frame"))), sample = static_cast<int>(Number(Get(root, L"sample")));
	int cases = 0, points = 0;
	for (auto item : Get(root, L"cases").Cast<JsonObject>()->fields)
	{
		auto name = ToUtf8(item->name.value);
		auto events = Get(item->value, L"events").Cast<JsonArray>();
		auto positions = Get(item->value, L"positions").Cast<JsonArray>();
		auto hold = Get(item->value, L"hold").Cast<JsonNumber>();
		auto glide = Start(limit, Number(Get(item->value, L"start")));
		vint next = 0;
		for (int i = 0; i < positions->items.Count(); i++)
		{
			for (int time = i ? (i - 1) * sample + frame : 0; time <= i * sample; time += frame)
			{
				for (; next < events->items.Count(); next++)
				{
					auto event = events->items[next].Cast<JsonArray>();
					if (Number(event->items[0]) > time) break;
					glide.Scroll(Number(event->items[1]), time, Glide::Source::Wheel);
				}
				glide.Step(time);
				if (hold && Number(hold) == time) glide.Hold();
			}
			CheckNear(glide.GetPosition(), Number(positions->items[i]), 0.5, name + " " + std::to_string(i * sample) + "ms");
			points++;
		}
		CHECK_EQ(next, events->items.Count());
		cases++;
	}
	CHECK_EQ(cases, 7);
	CHECK_EQ(points, 567);
}

TEST(Content_shorter_than_viewport)
{
	for (auto source : { Glide::Source::Wheel, Glide::Source::Touch, Glide::Source::Momentum })
	{
		for (double delta : { 80.0, -80.0 })
		{
			auto glide = Start(0, 0);
			glide.Scroll(delta, 0, source);
			CHECK_EQ(glide.IsMoving(), false);
			glide.Step(40);
			CHECK_EQ(glide.GetPosition(), 0.0);
		}
	}
}

// 按下时超过每秒 100 像素才算刹车
TEST(Press_stops_and_brakes_when_fast)
{
	auto fast = Flick(10000, 5000);
	fast.Step(700);
	double position = fast.GetPosition();
	CHECK_EQ(fast.Hold(), true);
	CHECK_EQ(fast.Hold(), false);
	fast.Step(2000);
	CHECK_EQ(fast.GetPosition(), position);

	auto slow = Flick(10000, 5000);
	slow.Step(1500);
	position = slow.GetPosition();
	CHECK_EQ(slow.IsMoving(), true);
	CHECK_EQ(slow.Hold(), false);
	CHECK_EQ(slow.IsMoving(), false);
	CHECK_EQ(slow.GetPosition(), position);
}

TEST(Touch_moves_one_to_one)
{
	auto glide = Start(1000, 0);
	for (int i = 1; i <= 100; i++)
	{
		glide.Scroll(4, i * 8, Glide::Source::Touch);
		CHECK_EQ(glide.GetPosition(), i * 4.0);
		CHECK_EQ(glide.IsMoving(), false);
	}
}

// 惯性一直没有结束，也要在碰到边界后弹回；手指重新滚动时照常响应
TEST(Momentum_bounces_without_waiting)
{
	auto glide = Start(1000, 990);
	glide.Scroll(40, 0, Glide::Source::Momentum);
	CheckNear(glide.GetPosition(), 1012.857, 0.001, "overshoot");
	for (int time = 8; time <= 368; time += 8) glide.Scroll(40, time, Glide::Source::Momentum);
	CHECK_EQ(glide.GetPosition(), 1000.0);
	CHECK_EQ(glide.IsMoving(), false);
	glide.Scroll(-30, 400, Glide::Source::Touch);
	CHECK_EQ(glide.GetPosition(), 970.0);
	glide.Scroll(-30, 408, Glide::Source::Momentum);
	CHECK_EQ(glide.GetPosition(), 940.0);
}

// 拉过头后停 90 毫秒弹回；弹回途中手指接着滚，从画面上的位置继续
TEST(Touch_pulls_past_the_edge)
{
	auto glide = Start(1000, 1000);
	glide.Scroll(180, 0, Glide::Source::Touch);
	CHECK_EQ(glide.GetPosition(), 1045.0);
	glide.Step(90);
	CHECK_EQ(glide.GetPosition(), 1045.0);
	glide.Step(91);
	glide.Step(131);
	double position = glide.GetPosition();
	CHECK_EQ(position < 1045 && position > 1000, true);
	auto resumed = glide;
	resumed.Scroll(0.5, 131, Glide::Source::Touch);
	CheckNear(resumed.GetPosition(), position, 0.5, "resumed");
	glide.Step(500);
	CHECK_EQ(glide.GetPosition(), 1000.0);
	CHECK_EQ(glide.IsMoving(), false);
}

TEST(Shorter_content_and_jump_cancel_the_glide)
{
	auto shorter = Flick(10000, 5000);
	shorter.Step(700);
	CHECK_EQ(shorter.SetLimit(300), true);
	CHECK_EQ(shorter.GetPosition(), 300.0);
	CHECK_EQ(shorter.IsMoving(), false);

	// 向上滑行途中变短：终点仍在范围内，画面上的位置已经越界
	auto upward = Start(10000, 9000);
	upward.Scroll(-1000, 0, Glide::Source::Wheel);
	upward.Step(16);
	CHECK_EQ(upward.GetPosition() > 8500, true);
	CHECK_EQ(upward.SetLimit(8500), true);
	upward.Step(32);
	CHECK_EQ(upward.GetPosition(), 8500.0);
	CHECK_EQ(upward.IsMoving(), false);

	auto jump = Flick(10000, 5000);
	jump.Step(700);
	jump.Jump(200);
	jump.Step(800);
	CHECK_EQ(jump.GetPosition(), 200.0);
	CHECK_EQ(jump.IsMoving(), false);

	// 高度的浮点误差不能打断回弹
	auto bounce = Flick(10000, 9500);
	bounce.Step(720);
	CHECK_EQ(bounce.SetLimit(10000 - 1e-9), false);
	CHECK_EQ(bounce.IsMoving(), true);
}

int main(int argc, char** argv)
{
	return RunTest(argc, argv);
}
