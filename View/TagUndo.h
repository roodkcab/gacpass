#pragma once
#include "Toast.h"
#include "ViewModel/GacPass.h"

namespace view
{
	// 标签操作的撤销提示：删除标签、解散分组、合并、批量加标签
	class TagUndo
	{
	public:
		TagUndo(Toast& _toast, vl::Ptr<gacpass::ITagViewModel> _tags) : toast(_toast), tags(_tags) {}

		// 做了可能需要撤销的操作之后调用
		void Offer();
		// 标签变化后调用。操作已经生效时收起提示，不留下点了没用的“撤销”
		void Refresh();

	private:
		Toast& toast;
		vl::Ptr<gacpass::ITagViewModel> tags;
		int64_t shown = 0;
	};
}
