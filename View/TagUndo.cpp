#include "TagUndo.h"

using namespace vl;
using namespace view;

void TagUndo::Offer()
{
	if (tags->GetUndoMessage() == L"") return;
	shown = toast.Show([this] { return tags->GetUndoMessage(); }, 6000, true, [this]
	{
		tags->Undo();
		toast.Hide();
	});
}

void TagUndo::Refresh()
{
	if (toast.IsShowing(shown) && tags->GetUndoMessage() == L"") toast.Hide();
}
