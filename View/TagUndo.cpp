#include "TagUndo.h"

using namespace vl;
using namespace view;

void TagUndo::Offer()
{
	auto message = tags->GetUndoMessage();
	if (message == L"") return;
	shown = toast.Show(message, 6000, true, [this]
	{
		tags->Undo();
		toast.Hide();
	});
}

void TagUndo::Refresh()
{
	if (toast.IsShowing(shown) && tags->GetUndoMessage() == L"") toast.Hide();
}
