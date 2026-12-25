#include "Test.h"
#include "View/Drag.h"

using view::Drag;

namespace
{
	// 目标：左边一大块 list，中间盖着 row；放下时记下名字
	struct Board
	{
		Drag drag;
		std::string dropped = "nothing";
		int lifted = 0;

		// 界面每次布局都重新登记
		void AddTargets()
		{
			drag.ClearTargets();
			drag.AddTarget("list", { 0, 0, 100, 100 }, [this] { dropped = "list"; });
			drag.AddTarget("row", { 0, 40, 100, 20 }, [this] { dropped = "row"; });
		}

		void Press()
		{
			drag.Press({ 200, 200 }, [this]
			{
				lifted++;
				drag.Lift("tag", [](const view::Point&) {});
			});
			AddTargets();
		}
	};
}

// 移动不到 5 像素仍是点击，松手时不放下任何东西
TEST(Small_movement_stays_a_click)
{
	Board board;
	board.Press();
	board.drag.AddTarget("under", { 190, 190, 20, 20 }, [&] { board.dropped = "under"; });
	CHECK_EQ(board.drag.Move({ 204.9, 200 }), false);
	CHECK_EQ(board.lifted, 0);
	CHECK_EQ(board.drag.IsOver("under"), false);
	CHECK_EQ(board.drag.Release({ 204.9, 200 }), false);
	CHECK_EQ(board.dropped, std::string("nothing"));

	// 松手以后再移动，也不会拖起来
	CHECK_EQ(board.drag.Move({ 50, 50 }), false);
	CHECK_EQ(board.lifted, 0);
}

TEST(Drop_goes_to_the_topmost_target)
{
	struct Case
	{
		view::Point point;
		std::string over;
	};
	for (auto& [point, over] : { Case{ { 50, 50 }, "row" }, Case{ { 50, 20 }, "list" }, Case{ { 150, 50 }, "nothing" } })
	{
		Board board;
		board.Press();
		CHECK_EQ(board.drag.Move({ 200, 195 }), true);
		CHECK_EQ(board.drag.Move(point), true);
		CHECK_EQ(board.lifted, 1);
		CHECK_EQ(board.drag.GetKind(), std::string("tag"));
		CHECK_EQ(board.drag.IsOver("row"), over == "row");
		CHECK_EQ(board.drag.IsOver("list"), over == "list");
		CHECK_EQ(board.drag.Release(point), true);
		CHECK_EQ(board.dropped, over);
		CHECK_EQ(board.drag.IsActive(), false);
	}
}

TEST(Cancelled_drag_drops_nothing)
{
	Board board;
	board.Press();
	board.drag.Move({ 50, 50 });
	board.drag.Cancel();
	CHECK_EQ(board.drag.GetKind(), std::string());
	board.AddTargets();
	CHECK_EQ(board.drag.Move({ 50, 45 }), false);
	CHECK_EQ(board.drag.IsOver("row"), false);
	CHECK_EQ(board.drag.Release({ 50, 45 }), false);
	CHECK_EQ(board.dropped, std::string("nothing"));
}

// 滚动区从 100 到 500，离边缘 36 像素以内开始滚
TEST(Scroll_speed_near_edges)
{
	CHECK_EQ(Drag::GetScrollSpeed(300, 100, 500), 0.0);
	CHECK_EQ(Drag::GetScrollSpeed(136, 100, 500), 0.0);
	CHECK_EQ(Drag::GetScrollSpeed(118, 100, 500), -0.3);
	CHECK_EQ(Drag::GetScrollSpeed(482, 100, 500), 0.3);
	CHECK_EQ(Drag::GetScrollSpeed(500, 100, 500), 0.6);
	CHECK_EQ(Drag::GetScrollSpeed(900, 100, 500), 0.6);
	CHECK_EQ(Drag::GetScrollSpeed(-50, 100, 500), -0.6);
	// 只有 80 高的滚动区，两边各 20 像素
	CHECK_EQ(Drag::GetScrollSpeed(125, 100, 180), 0.0);
	CHECK_EQ(Drag::GetScrollSpeed(110, 100, 180), -0.3);
}

int main(int argc, char** argv)
{
	return RunTest(argc, argv);
}
